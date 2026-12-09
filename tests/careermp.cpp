// Career in multiplayer: a guest joining a host that's in a career world plays it as a career too (careersession::beginGuest),
// with its own profile under the host's world rules. A host and a guest over loopback, each with its own sim and its own
// career folder (ScopedCareerDir is per thread: switched round each side's calls).
#include <unistd.h>

#include <cmath>
#include <fstream>
#include <functional>
#include <sstream>
#include <thread>

#include "../src/career.h"
#include "../src/careersession.h"
#include "../src/careerworld.h"
#include "../src/carsave.h"
#include "../src/net.h"
#include "../src/platform.h"
#include "../src/vehicles.h"
#include "harness.h"

namespace {

std::string mpDir(const std::string& name) {
    makeDir("build");
    makeDir("build/test-career");
    const std::string dir = "build/test-career/" + name;
    removeTree(dir);
    makeDir(dir);
    return dir;
}
int vehicleId(const char* id) {
    const auto& cat = vehicleCatalog();
    for (int v = 0; v < (int)cat.size(); v++)
        if (std::string(cat[v].id) == id) return v;
    return -1;
}
int ownVehicles(const Sim& sim) {
    int n = 0;
    for (const Car& c : sim.cars) n += !c.isProp() && !c.remote;
    return n;
}
bool fileThere(const std::string& path) { return (bool)std::ifstream(path); }
// A host on a free port (no LAN discovery: other tests use those ports).
int hostOn(NetSession& host, const std::string& name) {
    host.discovery = false;
    for (int p = 29300 + (int)(getpid() % 300); p < 29300 + 2000; p += 11)
        if (host.host(p, name, MAP_PROVING_GROUND)) return p;
    return -1;
}
// The client joins (blocking, on a thread) while the host answers.
bool joinLoop(NetSession& host, Sim& hostSim, NetSession& client, int port, const std::string& name, double& t) {
    bool joined = false, done = false;
    std::thread joiner([&] {
        joined = client.join("127.0.0.1:" + std::to_string(port), name, 3.0);
        done = true;
    });
    for (int k = 0; k < 600 && !done; k++) {
        host.receive(hostSim, t);
        usleep(5000);
        t += 0.005;
    }
    joiner.join();
    return joined;
}

}  // namespace

SCENARIO(careerMpGuest, "net/career-guest",
         "Joining a host in a career world: the guest plays it as a career with its own cash, parts and truck, sees and opens its caches, "
         "nothing leaks between the two careers, and leaving and rejoining keep the guest's progress; a sandbox host gives a sandbox game") {
    const std::string hostDir = mpDir("mp-host"), guestDir = mpDir("mp-guest");
    const int bronco = vehicleId("bronco"), tacoma = vehicleId("tacoma");
    double t = 0;

    // The guest's own career first: a Tacoma in its own world "Home", parked at that world's spawn, $1234.
    Sim gsim;
    gsim.world = World(MAP_PROVING_GROUND);
    gsim.setupEmpty();
    WorldSave home;
    V3 homeCom;
    Quat homeRot;
    {
        ScopedCareerDir g(guestDir);
        home = newWorld("Home", MAP_PROVING_GROUND, DIFF_LIGHT, MODE_PERSONAL, {});
        saveWorld(home);
        CareerSession own;
        careersession::begin(own, gsim, home, "BUDDY", tacoma);
        own.profile.cash = 1234;
        careersession::end(own, gsim);
        Career p;
        ctx.check("the guest's own profile is saved: $1234, a Tacoma in Home", p.loadProfile() && p.cash == 1234 && p.vehicles.size() == 1 &&
                                                                                  p.vehicles[0].vehicle == tacoma && p.vehicles[0].world == home.slug);
        ctx.check("(its Tacoma has a place in Home)", carsave::poseOf(p.vehicles[0].condition, homeCom, homeRot));
    }

    // The host: a Hardcore career world with a Bronco and $7777, one cache in it opened already.
    Sim& hsim = ctx.sim;
    hsim.setupEmpty();
    CareerSession hs;
    WorldSave hw;
    {
        ScopedCareerDir h(hostDir);
        hw = newWorld("Red Rock", MAP_PROVING_GROUND, DIFF_HARDCORE, MODE_PERSONAL, {});
        saveWorld(hw);
        careersession::begin(hs, hsim, hw, "HOSTY", bronco);
        hs.profile.cash = 7777;
        hs.world.opened.insert(std::to_string(MAP_PROVING_GROUND) + ":ALREADY OPEN");
    }
    NetSession host;
    host.careerNow = [&]() { return careersession::netInfo(hs); };
    const int port = hostOn(host, "HOSTY");
    ctx.check("host opens a session", port > 0, host.error);
    if (port <= 0) return;
    host.adopt(hsim);
    host.send(hsim, t);  // (the host's Bronco gets its id: the welcome then brings it)

    // ---- Joining: the client is told the host's career world.
    NetSession client;
    ctx.check("the guest is let in", joinLoop(host, hsim, client, port, "BUDDY", t), client.error);
    if (client.self < 0) return;
    client.adopt(gsim);
    ctx.check("the welcome says the host is in a career world", client.career.on);
    ctx.check("with its rules: Hardcore, personal, its name", client.career.diff == DIFF_HARDCORE && client.career.mode == MODE_PERSONAL &&
                                                                  client.career.name == "Red Rock" && client.career.slug == hw.slug);
    ctx.check("and its opened caches", client.career.opened.size() == 1 && client.career.opened[0] == std::to_string(MAP_PROVING_GROUND) + ":ALREADY OPEN");
    const V3 adoptSpot = gsim.cars[gsim.player].frame().com;

    CareerSession gs;
    {
        ScopedCareerDir g(guestDir);
        std::string why;
        ctx.check("the guest begins a career in the host's world", careersession::beginGuest(gs, gsim, client.career, client.players[0].name, "BUDDY", -1, &why), why);
    }
    // Mode.
    ctx.check("guest mode: a career, a guest in it", gs.active && gs.guest && gs.profile.on);
    ctx.check("the host's difficulty applies", gs.world.diff == DIFF_HARDCORE);
    ctx.check("its world isn't one of the guest's (no slug clash)", gs.world.slug != hw.slug && gs.world.slug != home.slug, gs.world.slug);
    // Money and profile.
    ctx.check("the guest's own cash, not the host's", gs.profile.cash == 1234, std::to_string(gs.profile.cash));
    ctx.check("the host's cash untouched", hs.profile.cash == 7777);
    const Car& gc = gsim.cars[gsim.player];
    ctx.check("in the guest's own Tacoma (profile slot 0), the only vehicle of its own", gc.spec->model == tacoma && gc.careerSlot == 0 && ownVehicles(gsim) == 1);
    ctx.check("where adopt parked it", std::hypot(gc.frame().com.x - adoptSpot.x, gc.frame().com.z - adoptSpot.z) < 1.0);
    int remotes = 0;
    for (const Car& c : gsim.cars) remotes += c.remote;
    ctx.check("the host's Bronco still there", remotes >= 1);
    ctx.check("the netInfo of a guest is off (a guest doesn't pass a career on)", !careersession::netInfo(gs).on);

    // Caches: the one the host opened shows opened. A guest's claim to have opened one goes to the host, which takes it only when
    // the guest is near it (claimNear: its truck, or on foot); too far, nobody is paid and it stays closed.
    CacheSpot opened, crate, far;
    opened.id = "ALREADY OPEN", opened.map = MAP_PROVING_GROUND, opened.cash = 999;
    ctx.check("the host's opened cache is opened for the guest", careersession::cacheOpened(gs, opened));
    ctx.check("and can't be opened again", careersession::openCache(gs, gsim, opened).empty() && gs.profile.cash == 1234);
    // The host sees the guest's Tacoma where it is.
    auto frames = [&](int n) {
        for (int k = 0; k < n; k++) {
            host.send(hsim, t);
            host.receive(hsim, t);
            client.receive(gsim, t);
            client.send(gsim, t);
            usleep(2000);
            t += 0.002;
        }
    };
    frames(150);
    const Car* seen = nullptr;
    for (const Car& c : hsim.cars)
        if (c.remote && c.netId && NetSession::ownerOf(c.netId) == client.self) seen = &c;
    ctx.check("the host has the guest's truck", seen != nullptr);
    const V3 truck = gsim.cars[gsim.player].frame().com;
    if (seen) ctx.check("where it is (1 m)", std::hypot(seen->frame().com.x - truck.x, seen->frame().com.z - truck.z) < 1.0);
    crate.id = "TEST CRATE", crate.map = MAP_PROVING_GROUND, crate.cash = 300, crate.at = V3(truck.x + 3, 0, truck.z);
    far.id = "FAR CRATE", far.map = MAP_PROVING_GROUND, far.cash = 500, far.at = V3(truck.x + 200, 0, truck.z);
    ctx.check("a closed one shows closed", !careersession::cacheOpened(gs, crate) && !careersession::cacheOpened(gs, far));

    // The far claim: refused, nothing for anyone, still closed.
    bool acc = true;
    {
        ScopedCareerDir h(hostDir);
        ctx.check("a claim 200 m off is refused, paying nothing", careersession::hostClaim(hs, hsim, client.self, {}, far, acc).empty() && !acc);
    }
    ctx.check("the far crate stays closed for the host", !careersession::cacheOpened(hs, far) && hs.profile.cash == 7777);
    ctx.check("and the guest (it only asked)", !careersession::cacheOpened(gs, far) && gs.profile.cash == 1234);
    ctx.check("just past reach + margin is refused too",
              !careersession::claimNear(hsim, client.self, {V3(far.at.x + careersession::kCacheReach + careersession::kClaimMargin + 0.5, 0, far.at.z)}, far));
    ctx.check("someone else's truck by it doesn't count", !careersession::claimNear(hsim, client.self + 1, {}, crate));
    ctx.check("on foot by it counts (no truck needed)", careersession::claimNear(hsim, client.self, {V3(far.at.x + careersession::kCacheReach, 0, far.at.z)}, far));

    // The near claim: taken. The host opens it and is paid; it tells everyone, and the guest takes its own.
    {
        ScopedCareerDir h(hostDir);
        ctx.check("a claim by the guest's truck is taken", !careersession::hostClaim(hs, hsim, client.self, {}, crate, acc).empty() && acc);
    }
    ctx.check("it counts for the host, into the host's own cash", hs.profile.cash == 7777 + 300 && careersession::cacheOpened(hs, crate));
    host.sendGame("cache " + std::to_string(MAP_PROVING_GROUND) + " " + crate.id);  // (as the game says it: from the host)
    bool heard = false;
    for (int k = 0; k < 200 && !heard; k++) {
        frames(1);
        for (const NetSession::GameMsg& m : client.gameIn)
            if (m.player == 0 && m.text == "cache " + std::to_string(MAP_PROVING_GROUND) + " TEST CRATE") heard = true;
        client.gameIn.clear();
    }
    ctx.check("the guest hears it from the host", heard);
    {
        ScopedCareerDir g(guestDir);
        ctx.check("and takes its own: $300 to the guest", !careersession::openCache(gs, gsim, crate).empty() && gs.profile.cash == 1534);
    }
    ctx.check("the host's cash isn't changed by the guest's", hs.profile.cash == 8077);

    // Nothing leaks on disk: each folder has its own profile; the guest writes no world.
    {
        ScopedCareerDir g(guestDir);
        Career p;
        const bool loaded = p.loadProfile();
        ctx.check("the guest's profile on disk: its own $1534", loaded && p.cash == 1534, std::to_string(p.cash));
        ctx.check("no world of the host's written in the guest's folder", !fileThere(guestDir + "/worlds/" + hw.slug + "/world.txt") &&
                                                                                !isDir(guestDir + "/worlds/" + gs.world.slug));
    }
    {
        ScopedCareerDir h(hostDir);
        Career p;
        const bool loaded = p.loadProfile();
        ctx.check("the host's profile on disk: its own $8077", loaded && p.cash == 8077, std::to_string(p.cash));
        WorldSave back;
        ctx.check("the host's world has the cache opened", loadWorld(hw.slug, back) && back.opened.count(std::to_string(MAP_PROVING_GROUND) + ":TEST CRATE"));
    }

    // ---- Leaving: the Tacoma, driven off 40 m and dented in the visit, goes home in that shape, to where it was parked.
    {
        Car& me = gsim.cars[gsim.player];
        me.translate(V3(40, 0, 0));
        for (size_t k = 0; k < me.beams.size(); k += 7)
            if (me.beams[k].type == BEAM_BODY) me.beams[k].L0 *= 1.02;
        me.handbrake = 1;
        for (int k = 0; k < 90; k++) gsim.advance(Ctx::kFrame, 1000);
    }
    const std::vector<int16_t> dents = net::carDents(gsim.cars[gsim.player]);
    {
        ScopedCareerDir g(guestDir);
        careersession::end(gs, gsim);
    }
    client.close();
    for (int k = 0; k < 50; k++) host.receive(hsim, t), usleep(2000), t += 0.002;
    ctx.check("left: career off, no longer a guest", !gs.active && !gs.guest && !gs.profile.on);
    {
        ScopedCareerDir g(guestDir);
        Career p;
        V3 com;
        Quat rot;
        ctx.check("the profile kept the cash", p.loadProfile() && p.cash == 1534);
        ctx.check("the Tacoma is still in Home", p.vehicles.size() == 1 && p.vehicles[0].world == home.slug);
        const bool posed = carsave::poseOf(p.vehicles[0].condition, com, rot);
        ctx.check("standing where it was parked there", posed && len(com - homeCom) < 1e-3, std::to_string(len(com - homeCom)) + " m");
    }

    // ---- Rejoining: the progress is there, the cache the guest opened is opened.
    NetSession again;
    ctx.check("rejoins", joinLoop(host, hsim, again, port, "BUDDY", t), again.error);
    if (again.self < 0) return;
    again.adopt(gsim);
    ctx.check("still a career world, with the cache opened in it", again.career.on && again.career.opened.size() == 2);
    CareerSession gs2;
    {
        ScopedCareerDir g(guestDir);
        std::string why;
        ctx.check("a guest again", careersession::beginGuest(gs2, gsim, again.career, again.players[0].name, "BUDDY", -1, &why), why);
    }
    ctx.check("with its own cash", gs2.profile.cash == 1534);
    ctx.check("the crate it opened is opened, and pays nothing again", careersession::cacheOpened(gs2, crate) && careersession::openCache(gs2, gsim, crate).empty());
    double off = 0;
    {
        const std::vector<int16_t> now = net::carDents(gsim.cars[gsim.player]);
        if (now.size() != dents.size()) off = 1e9;
        for (size_t i = 0; i + 2 < now.size() && i + 2 < dents.size(); i += 3)
            off = std::max(off, std::sqrt(std::pow(now[i] - dents[i], 2.0) + std::pow(now[i + 1] - dents[i + 1], 2.0) + std::pow(now[i + 2] - dents[i + 2], 2.0)));
    }
    ctx.check("the Tacoma came back with its dents (2 mm)", off <= 2, std::to_string(off) + " mm");
    {
        ScopedCareerDir g(guestDir);
        careersession::end(gs2, gsim);
    }
    again.close();
    for (int k = 0; k < 50; k++) host.receive(hsim, t), usleep(2000), t += 0.002;

    // ---- Home again: the Tacoma is in Home where it was left, dented.
    {
        ScopedCareerDir g(guestDir);
        Sim homeSim;
        homeSim.world = World(MAP_PROVING_GROUND);
        homeSim.setupEmpty();
        WorldSave h2;
        loadWorld(home.slug, h2);
        CareerSession back;  // (reads the profile from disk: what the visits left in it)
        careersession::begin(back, homeSim, h2, "BUDDY");
        const Car& c = homeSim.cars[homeSim.player];
        ctx.check("home: in the Tacoma, where it was parked", c.spec->model == tacoma && len(c.frame().com - homeCom) < 0.1, std::to_string(len(c.frame().com - homeCom)) + " m");
        ctx.check("home: $1534", back.profile.cash == 1534);
    }

    // ---- A host that leaves its career (or never was in one): whoever joins gets a sandbox game.
    {
        ScopedCareerDir h(hostDir);
        careersession::end(hs, hsim);
    }
    ctx.check("the host's netInfo is off out of its career", !careersession::netInfo(hs).on);
    NetSession third;
    ctx.check("joins the sandbox host", joinLoop(host, hsim, third, port, "BUDDY", t), third.error);
    ctx.check("no career in the welcome", third.self >= 0 && !third.career.on);
    third.close();
    host.close();
}
