// baja/kicker-jump replica: vehicle argv[1] (default 8, the Baja) at argv[2] km/h (default 72).
// Every argv[3] s (default 0.02) from 45 m on: position, pitch (+ nose up) and its rate, the
// load on each axle and each axle's coil-over length against its ride length (+ extended) and
// its speed; the angular momentum about the CG, the pitch inertia and the tires' normal-load torque
// (+ nose down). Then the pitch and pitch rate leaving the lip and at touchdown, each step that
// added damage, and the damage at the end.
// Switches: CZ_LIFTX (where it lifts, default 53), CZ_LIFTT (throttle after, default 0.1),
// CZ_LIFTDRIVE=1 (lift when the driven hubs pass CZ_LIFTX, as the test now does, not the body's
// centre), CZ_FC / CZ_RC (scale the front / rear dampers), CZ_MASSFILE + CZ_MASSX0/X1/Y0/Y1 (take
// node masses from nodemass's output in a box: which part of a change in the mass map matters).
#define private public
#define protected public
#include "../../../tests/harness.h"
#include "../../../src/vehicles.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
int main(int argc, char** argv) {
    const int vi = argc > 1 ? atoi(argv[1]) : 8;
    const double vJump = argc > 2 ? atof(argv[2]) : 72;
    const double every = argc > 3 ? atof(argv[3]) : 0.02;
    Sim sim;
    Ctx ctx(sim);
    Car& c = ctx.add(vehicleCatalog()[vi], 10, -30, 0);
    ctx.focus(c);
    // CZ_MASSFILE (nodemass's output): take those masses for the nodes with x in
    // [CZ_MASSX0, CZ_MASSX1) and y in [CZ_MASSY0, CZ_MASSY1) (rest positions), to see which part of a
    // change in the build's mass map matters.
    if (const char* mf = getenv("CZ_MASSFILE")) {
        auto ev = [](const char* k, double d) { return getenv(k) ? atof(getenv(k)) : d; };
        const double x0 = ev("CZ_MASSX0", -9), x1 = ev("CZ_MASSX1", 9), y0 = ev("CZ_MASSY0", -9), y1 = ev("CZ_MASSY1", 9);
        FILE* f = fopen(mf, "r");
        int i, b;
        double x, y, z, m, moved = 0;
        while (f && fscanf(f, "%d %lf %lf %lf %lf %d", &i, &x, &y, &z, &m, &b) == 6)
            if (x >= x0 && x < x1 && y >= y0 && y < y1) moved += m - c.nodes[i].m, c.nodes[i].m = m;
        if (f) fclose(f);
        std::printf("mass file: %+.2f kg\n", moved);
    }
    // CZ_FC / CZ_RC: scale the front / rear dampers (sensitivity).
    for (const Wheel& w : c.wheels) {
        const char* e = getenv(w.front ? "CZ_FC" : "CZ_RC");
        if (e) c.beams[w.spring].c *= atof(e);
    }
    ctx.run(1.0);
    ctx.launch(c, vJump / 3.6);
    const double base = c.frame().com.y;
    double lastP = 0, lastT = ctx.t, nextPrint = 0, landT = -1, airStart = -1;
    bool flying = false;
    auto pitchOf = [&] { return std::asin(clampd(c.frame().fwd.y, -1, 1)) * 180 / M_PI; };
    lastP = pitchOf();
    double springLast[4];
    for (int i = 0; i < 4; i++) springLast[i] = len(c.nodes[c.beams[c.wheels[i].spring].a].p - c.nodes[c.beams[c.wheels[i].spring].b].p);
    ctx.runUntil(6.0, [&] { return landT > 0 && ctx.t > landT + 0.6; }, [&] {
        static const double liftX = getenv("CZ_LIFTX") ? atof(getenv("CZ_LIFTX")) : 53;  // where the test lifts
        static const double liftThr = getenv("CZ_LIFTT") ? atof(getenv("CZ_LIFTT")) : 0.1;
        double driveX = 1e9;  // the rearmost driven hub
        for (const Wheel& w : c.wheels)
            if (w.driven) driveX = std::min(driveX, (c.nodes[w.inner].p.x + c.nodes[w.outer].p.x) * 0.5);
        c.throttle = (getenv("CZ_LIFTDRIVE") ? driveX : c.frame().com.x) < liftX ? clampd((vJump - speedKmh(c)) * 0.2, 0, 1) : liftThr;
        c.steer = clampd(-0.05 * (c.frame().com.z + 30), -0.1, 0.1);
        const double p = pitchOf(), dt = ctx.t - lastT, rate = dt > 0 ? (p - lastP) / dt : 0;
        lastP = p, lastT = ctx.t;
        bool off = true;
        for (const Wheel& w : c.wheels) off &= w.load == 0;
        double lf = 0, lr = 0, sf = 0, sr = 0, vf = 0, vr = 0;
        for (int i = 0; i < 4; i++) {
            const Wheel& w = c.wheels[i];
            const Beam& b = c.beams[w.spring];
            const double l = len(c.nodes[b.a].p - c.nodes[b.b].p);
            const double v = dt > 0 ? (l - springLast[i]) / dt : 0;
            springLast[i] = l;
            (w.front ? lf : lr) += w.load;
            (w.front ? sf : sr) += (l - w.springRest) * 500;  // mm, average of two
            (w.front ? vf : vr) += v * 0.5;
        }
        const V3 com = c.frame().com;
        static double lastDmg = 0;
        if (c.damage - lastDmg > 0.002) {
            std::printf("DMG t %.3f x %.2f h %.2f pitch %.1f damage %.2f %% (+%.2f) loads", ctx.t, com.x, com.y - base, p, c.damage * 100, (c.damage - lastDmg) * 100);
            for (const Wheel& w : c.wheels) std::printf(" %.0f", w.load);
            double nx = -1e9;
            for (const Node& n : c.nodes) nx = std::max(nx, n.p.x);
            std::printf(" | nose x %.2f, front hubs", nx);
            for (const Wheel& w : c.wheels)
                if (w.front) std::printf(" (%.2f, %.2f; contact %.2f, %.2f)", (c.nodes[w.inner].p.x + c.nodes[w.outer].p.x) * 0.5, (c.nodes[w.inner].p.y + c.nodes[w.outer].p.y) * 0.5, w.contact.x, w.contact.y);
            std::printf("\n");
            lastDmg = c.damage;
        }
        // Angular momentum about the CG around the car's left axis (+ nose up... sign checked
        // against the pitch rate below), and the pitch inertia about the same axis.
        const V3 ax = c.frame().left;
        double Lp = 0, Ip = 0, Mt = 0;
        V3 vcm;
        for (const Node& n : c.nodes) vcm += n.v * n.m, Mt += n.m;
        vcm = vcm / Mt;
        for (const Node& n : c.nodes) {
            const V3 r = n.p - com, rp = r - ax * dot(r, ax);
            Lp += n.m * dot(cross(r, n.v - vcm), ax);
            Ip += n.m * dot(rp, rp);
        }
        // Torque about the CG from the tires' normal loads, ramp normal on the kicker's face.
        double tq = 0;
        for (const Wheel& w : c.wheels)
            if (w.load > 0) {
                const double th = w.contact.x > 40 && w.contact.x < 53.05 ? std::atan2(3.4, 13.0) : 0;
                const V3 nrm(-std::sin(th), std::cos(th), 0);
                tq += dot(cross(w.contact - com, nrm * w.load), ax);
            }
        if (off && com.y - base > 1.0) {
            if (!flying && airStart < 0) {
                airStart = ctx.t;
                std::printf("AIRBORNE t %.3f x %.2f pitch %.2f rate %.1f deg/s\n", ctx.t, com.x, p, rate);
            }
            flying = true;
        } else if (flying && com.x > 55) {
            flying = false;
            if (landT < 0) {
                landT = ctx.t;
                std::printf("TOUCHDOWN t %.3f x %.2f pitch %.2f rate %.1f deg/s (air %.2f s)\n", ctx.t, com.x, p, rate, ctx.t - airStart);
            }
        }
        if (com.x > 40 && ctx.t >= nextPrint && (landT < 0 || ctx.t < landT + 0.1)) {
            nextPrint = ctx.t + every;
            std::printf("t %.3f x %6.2f h %5.2f pitch %6.2f rate %6.1f | load F %5.0f R %5.0f | coil F %+6.0f mm %+5.2f m/s  R %+6.0f mm %+5.2f m/s | %.1f km/h | L %+6.0f I %4.0f w %+6.1f tq %+6.0f\n", ctx.t, com.x,
                        com.y - base, p, rate, lf, lr, sf, vf, sr, vr, speedKmh(c), Lp, Ip, Lp / Ip * 180 / M_PI, tq);
        }
    });
    std::printf("DAMAGE %.2f %% engine %.3f\n", c.damage * 100, c.engineHealth);
}
