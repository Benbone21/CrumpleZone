// Frame hitches on the big map (branch wip/hitches): the streaming does a bounded piece of work at a time and
// keeps what the shaders read right; the physics pool stops waiting on a worker the machine isn't running.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

#include "../src/autopilot.h"
#include "../src/bgwork.h"
#include "../src/physics_workers.h"
#include "../src/vehicles.h"
#include "../src/streamwin.h"
#include "harness.h"

SCENARIO(streamWindowWalk, "hitches/texture-window", "The terrain texture's window follows a drive across the big map a 32-cell strip at a time, every texel in it right throughout") {
    const int n = 8193, w = 2048, slack = 160, stepCells = 32;  // (the big map's grid, render.cpp's window)
    std::vector<int> held((size_t)w * w);  // each texel: which cell it holds (i * n + j)
    // A route that wanders: out along a diagonal, a zigzag, back the other way, past the map's corner.
    std::vector<std::pair<double, double>> legs = {{600, 600}, {7600, 7600}, {7000, 1200}, {1500, 3000}, {4000, 8100}, {8150, 40}, {300, 7900}};
    double x = legs[0].first, z = legs[0].second;
    int winI = streamwin::start((int)x, n, w), winJ = streamwin::start((int)z, n, w);
    for (int a = 0; a < w; a++)
        for (int b = 0; b < w; b++) held[(size_t)((winI + a) % w) * w + (winJ + b) % w] = (winI + a) * n + (winJ + b);
    bool moving = false, right = true, jumped = false;
    int biggest = 0, steps = 0, pendingFrames = 0;
    double closest = 1e9;  // nearest the camera came to the window's edge (cells)
    streamwin::Step pending;
    bool havePending = false;
    auto texelsRight = [&](int i0, int i1, int j0, int j1, int stride) {
        for (int i = i0; i <= i1; i += stride)
            for (int j = j0; j <= j1; j += stride)
                if (held[(size_t)(i % w) * w + j % w] != i * n + j) return false;
        return true;
    };
    long frame = 0;
    for (size_t l = 1; l < legs.size(); l++) {
        const double tx = legs[l].first, tz = legs[l].second;
        while (std::hypot(tx - x, tz - z) > 1) {
            const double d = std::hypot(tx - x, tz - z), v = std::min(d, 0.9);  // ~54 m/s at 60 fps
            x += (tx - x) / d * v, z += (tz - z) / d * v;
            frame++;
            // The background's strip lands a few frames after it was asked for.
            if (havePending && --pendingFrames <= 0) {
                for (const streamwin::Piece& p : pending.pieces)
                    for (int a = 0; a < p.cw; a++)
                        for (int b = 0; b < p.ch; b++) held[(size_t)((p.a0 + a) % w) * w + (p.b0 + b) % w] = (p.a0 + a) * n + (p.b0 + b);
                winI = pending.toI, winJ = pending.toJ, havePending = false;
            }
            const int wi = streamwin::start((int)std::lround(x), n, w), wj = streamwin::start((int)std::lround(z), n, w);
            if (std::abs(wi - winI) >= w / 2 || std::abs(wj - winJ) >= w / 2) jumped = true;
            if (!havePending) {
                pending = streamwin::next(winI, winJ, wi, wj, w, n, slack, stepCells, moving);
                if (!pending.pieces.empty()) {
                    int cells = 0;
                    for (const streamwin::Piece& p : pending.pieces) cells += p.cw * p.ch;
                    biggest = std::max(biggest, cells), steps++;
                    havePending = true, pendingFrames = 4;
                }
            }
            const double cx = x, cz = z;
            // (How near the camera is to an edge of the window that isn't the map's own edge.)
            double edge = 1e9;
            if (winI > 0) edge = std::min(edge, cx - winI);
            if (winI < n - w) edge = std::min(edge, winI + w - 1 - cx);
            if (winJ > 0) edge = std::min(edge, cz - winJ);
            if (winJ < n - w) edge = std::min(edge, winJ + w - 1 - cz);
            closest = std::min(closest, edge);
            // The window's edges every frame, and all of it now and then.
            if (right) right = texelsRight(winI, winI + w - 1, winJ, winJ, 1) && texelsRight(winI, winI + w - 1, winJ + w - 1, winJ + w - 1, 1) &&
                               texelsRight(winI, winI, winJ, winJ + w - 1, 1) && texelsRight(winI + w - 1, winI + w - 1, winJ, winJ + w - 1, 1);
            if (right && frame % 2000 == 0) right = texelsRight(winI, winI + w - 1, winJ, winJ + w - 1, 1);
        }
    }
    ctx.check("every texel inside the window holds its own cell, every frame of the drive", right);
    ctx.check("it never had to load the whole window at once (no jump)", !jumped);
    ctx.check("each step brings in at most a 32 x 2048 strip (the background's piece of work, the frame's upload)", biggest > 0 && biggest <= stepCells * w);
    ctx.metric("the camera's nearest approach to the window's edge, away from the map's", closest, "cells", 700, 1100);
    ctx.metric("steps over the drive", (double)steps, "", 100, 20000);
}

SCENARIO(poolContentionGuard, "hitches/pool-guard", "A physics pool whose workers stall (a busy machine) falls back to running its batches on the caller, and every job still runs once") {
    PhysicsWorkers pool(3);
    const std::thread::id caller = std::this_thread::get_id();
    std::vector<std::atomic<int>> hits(8);
    bool once = true;
    int batches = 0;
    for (; batches < 200 && !pool.serialNow(); batches++) {
        for (auto& h : hits) h = 0;
        pool.run(8, [&](int i) {
            if (std::this_thread::get_id() != caller) std::this_thread::sleep_for(std::chrono::milliseconds(2));  // (a worker that wasn't scheduled)
            hits[i]++;
        });
        for (auto& h : hits) once &= h == 1;
    }
    ctx.check("stalled workers: it falls back to the caller within a few batches", pool.serialNow() && pool.fallbacks() == 1 && batches < 20);
    for (auto& h : hits) h = 0;
    pool.run(8, [&](int i) { hits[i] += std::this_thread::get_id() == caller ? 1 : 100; });
    for (auto& h : hits) once &= h == 1;
    ctx.check("while it's fallen back the batch runs on the caller alone", once);
}

namespace {
bool samePath(const std::vector<V3>& a, const std::vector<V3>& b) {
    if (a.size() != b.size()) return false;
    for (size_t k = 0; k < a.size(); k++)
        if (a[k].x != b[k].x || a[k].y != b[k].y || a[k].z != b[k].z) return false;
    return true;
}
}  // namespace

SCENARIO(pilotReplanBackground, "hitches/pilot-replan", "A replan made in the background: the old route drives on meanwhile, the new one goes in once made, and the same as one made at once") {
    Car& c = ctx.add(vehicleCatalog()[2], -110, -110, 0);
    ctx.focus(c);
    ctx.run(0.5);
    const World& w = ctx.sim.world;
    pilotStart(c, w, V3(120, 0, -110), "THE FAR SIDE", 30 / 3.6, PILOT_ANYWHERE);
    ctx.check("the first route is planned at once", c.pilot.active && c.pilot.path.size() >= 2);
    const std::vector<V3> first = c.pilot.path;
    const V3 from = c.frame().com, goal(100, 0, 60);
    pilotReplan(c, w, from, goal, 1.0, 1);
    const bool keptOld = samePath(c.pilot.path, first) && c.pilot.replanning != nullptr;
    waitWorldReaders();
    pilotTakeReplan(c, w);
    const std::vector<V3> background = c.pilot.path;
    std::vector<V3> now;
    planRoute(w, *c.spec, from, goal, c.pilot.route, c.pilot.avoid, now, 1.0);
    ctx.check("while it's being made the old route stays", keptOld);
    ctx.check("once made it goes in, the same route as one made at once", !c.pilot.replanning && samePath(background, now) && !samePath(background, first));
    pilotReplan(c, w, from, V3(120, 0, -110), 1.0, 1);
    waitWorldReaders();
    c.pilot.active = false;  // (stopped meanwhile: what was made is dropped)
    pilotTakeReplan(c, w);
    ctx.check("a replan that lands after the autopilot stopped is dropped", samePath(c.pilot.path, background) && !c.pilot.replanning);
}

#include "../src/procworld.h"

// The guest's 50 s freeze (wip/host-hitches): a straggler's truck blown apart out past the procedural window's edge (nodes km apart)
// was brought back to the group by mpdistance's teleportCar, and poleFreeShift searched for a way out round an outline km across:
// polesNear over every pole in the window, each looked for again in what it had found (quadratic), thousands of times.
SCENARIO(teleportBlownApart, "hitches/teleport-blown-apart", "Teleporting a car blown apart (nodes km apart) is quick and rebuilds it where it's put; polesNear over the whole window finds each pole once, in the order it always did") {
    int64_t sx0, sz0;
    double yaw0;
    proc::ProcWorld::forSeed(12345).start(sx0, sz0, yaw0);
    World::procSeed = 12345, World::procOriginSet = true, World::procOriginX = sx0, World::procOriginZ = sz0;
    ctx.sim.world = World(MAP_PROCEDURAL);
    World::procOriginSet = false;
    const World& w = ctx.sim.world;
    ctx.check("(a window with a forest in it)", w.poles.size() > 5000, std::to_string(w.poles.size()) + " poles");
    // polesNear: the old way (each looked for in what's found) against the new, on a small box and the whole window.
    auto naive = [&](const V3& mn, const V3& mx) {
        std::vector<int> out;
        const double half = w.halfSize(), cell = 16.0;
        const int n = (int)(2 * half / cell);
        auto cellOf = [&](double v) { return std::min(std::max((int)((v + half) / cell), 0), n - 1); };
        for (int ix = cellOf(mn.x); ix <= cellOf(mx.x); ix++)
            for (int iz = cellOf(mn.z); iz <= cellOf(mx.z); iz++) {
                std::vector<int> here;  // (the cell's list: the poles whose box touches it, in index order)
                for (int pi = 0; pi < (int)w.poles.size(); pi++) {
                    const Pole& p = w.poles[pi];
                    const double r = p.r + 2.0;
                    if (cellOf(p.x - r) <= ix && ix <= cellOf(p.x + r) && cellOf(p.z - r) <= iz && iz <= cellOf(p.z + r)) here.push_back(pi);
                }
                for (int pi : here) {
                    const Pole& p = w.poles[pi];
                    if (p.x + p.r < mn.x || p.x - p.r > mx.x || p.z + p.r < mn.z || p.z - p.r > mx.z) continue;
                    if (std::find(out.begin(), out.end(), pi) == out.end()) out.push_back(pi);
                }
            }
        return out;
    };
    const V3 sp = w.spawn;
    for (size_t k : {(size_t)0, w.poles.size() / 3, w.poles.size() / 2})
        for (double r : {6.0, 60.0}) {
            const V3 c(w.poles[k].x, 0, w.poles[k].z);  // (round a tree: a forest's worth of poles, each in a few cells)
            std::vector<int> got;
            w.polesNear(c - V3(r, 0, r), c + V3(r, 0, r), got);
            ctx.check("polesNear " + std::to_string((int)r) + " m round pole " + std::to_string(k) + ": the same poles in the same order as before",
                      !got.empty() && got == naive(c - V3(r, 0, r), c + V3(r, 0, r)), std::to_string(got.size()) + " poles");
        }
    {
        std::vector<int> got = {7};  // (already in the list: not found again)
        w.polesNear(V3(-1e4, 0, -1e4), V3(1e4, 0, 1e4), got);
        std::vector<int> sorted = got;
        std::sort(sorted.begin(), sorted.end());
        ctx.check("polesNear over the whole window: every pole once (and one already in the list not again)",
                  got.size() == w.poles.size() && std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end() && got[0] == 7);
    }
    // A truck blown apart: its nodes flung over km (as the straggler's was: an outline 20 km across, 15 km up).
    Car& c = ctx.add(vehicleCatalog()[3], sp.x, sp.z, 0);
    ctx.check("a truck as built isn't blown apart", !Sim::blownApart(c));
    uint32_t rng = 1;
    for (Node& n : c.nodes) {
        rng = rng * 1664525u + 1013904223u;
        const double a = (rng >> 8) / 16777216.0;
        n.p += V3((a - 0.3) * 9000, a * 6000, (0.5 - a) * 7000);
    }
    ctx.check("flung about, it is", Sim::blownApart(c));
    const auto t0 = std::chrono::steady_clock::now();
    ctx.sim.teleportCar(ctx.sim.player, sp.x + 40, sp.z + 40, 0.5);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    ctx.metric("teleporting it", ms, "ms", 0, 250);
    const V3 at = ctx.sim.cars[ctx.sim.player].frame().com;
    ctx.check("rebuilt whole where it was put", !Sim::blownApart(ctx.sim.cars[ctx.sim.player]) && std::hypot(at.x - sp.x - 40, at.z - sp.z - 40) < 15);
    ctx.run(2.0);
    ctx.check("and it sits there in one piece", ctx.sim.cars[ctx.sim.player].finite() && !Sim::blownApart(ctx.sim.cars[ctx.sim.player]));
}

// Why the guest's truck was blown apart in the first place: parked out past the window's edge while the group drove on, where the
// land is the edge's heights carried on out (World::height clamps). Each slide brought a window with another edge, and the ground
// jumped metres up through the truck: 3851 m/s at the first. Now shiftSim sets one out there down on the new ground.
SCENARIO(slideOutsideWindow, "hitches/slide-outside-window", "A truck parked out past the window's edge rides out eight slides whole (the ground there changes with each); one in the window is only moved, to the bit") {
    int64_t sx0, sz0;
    double yaw0;
    proc::ProcWorld::forSeed(12345).start(sx0, sz0, yaw0);
    auto windowAt = [&](int64_t ox, int64_t oz) {
        World::procSeed = 12345, World::procOriginSet = true, World::procOriginX = ox, World::procOriginZ = oz;
        World w(MAP_PROCEDURAL);
        World::procOriginSet = false;
        return w;
    };
    // (The truck out there in a Sim of its own, stepped as the harness does: out there the land's an edge's heights carried on,
    // spikes metres high a few metres apart, and the harness's check of nodes against the heights between grid points isn't
    // meaningful on it. What's tested is that it stays whole, and how fast anything goes.)
    Sim out;
    out.world = windowAt(sx0, sz0);
    out.addCar(vehicleCatalog()[3], V3(0, out.world.clearY(0, 0) + 0.6, 0), 0, V3(0.2, 0.2, 0.2));
    out.player = 0;
    out.teleportCar(0, 1700, 0, 0);
    auto runOut = [&](double secs, double& fastest) {
        for (double t = 0; t < secs; t += Ctx::kFrame) {
            out.advance(Ctx::kFrame, 1000);
            for (const Node& n : out.cars[0].nodes) fastest = std::max(fastest, len(n.v));
        }
    };
    double fastest = 0;
    runOut(3.0, fastest);
    fastest = 0;
    ctx.sim.world = out.world;
    ctx.add(vehicleCatalog()[3], -1400, 0, 0);  // (in the window: each slide moves the land 512 m toward +x, and this one with it)
    ctx.run(3.0);
    int64_t ox = out.world.proc.ox, oz = out.world.proc.oz;
    bool whole = true, exact = true;
    int checked = 0;
    for (int k = 0; k < 8; k++) {
        const int64_t nox = ox - 512, noz = oz + 256 * ((k % 3) - 1);
        const V3 d((double)(ox - nox), 0, (double)(oz - noz));
        Car& in = ctx.sim.cars[0];
        std::vector<V3> before;
        for (const Node& n : in.nodes) before.push_back(n.p);
        out.world = windowAt(nox, noz);
        proc::shiftSim(out, d);
        ctx.sim.world = out.world;
        proc::shiftSim(ctx.sim, d);
        const double h = ctx.sim.world.halfSize() - 50;
        if (std::max(std::max(std::fabs(in.bbMin.x), std::fabs(in.bbMax.x)), std::max(std::fabs(in.bbMin.z), std::fabs(in.bbMax.z))) < h) {
            checked++;
            for (size_t i = 0; i < before.size(); i++)
                exact = exact && in.nodes[i].p.x == before[i].x + d.x && in.nodes[i].p.y == before[i].y && in.nodes[i].p.z == before[i].z + d.z;
        }
        ox = nox, oz = noz;
        runOut(3.0, fastest);
        ctx.run(3.0);
        whole &= !Sim::blownApart(out.cars[0]) && out.cars[0].finite();
    }
    const V3 p = out.cars[0].frame().com;
    ctx.check("(still out past the window's edge)", std::max(std::fabs(p.x), std::fabs(p.z)) > out.world.halfSize());
    ctx.check("whole after every slide", whole);
    ctx.metric("fastest any node went", fastest, "m/s", 0, 40);
    ctx.check("a truck in the window: moved by each slide, nothing else", exact && checked >= 3, std::to_string(checked) + " slides");
}
