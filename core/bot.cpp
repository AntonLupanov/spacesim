#include "bot.h"

namespace sim {
double CanyonBot::targetAltitude(double s, double clear) {
    const double low = -Terrain::canyonDepth + clear;
    return 8000 + (low - 8000) * smoothstep(-20000, 12000, s);
}

Input CanyonBot::control(const Sim& sim) const {
    Input in;
    in.hold = Hold::Prograde;
    if (sim.body != ENCELADUS || sim.status != Status::Flying) return in;
    const Body& b = sim.cur();
    const Terrain& T = *sim.terrain;
    const Vec3 up = b.toFixed(normalize(sim.s.r), sim.t);
    double s, t;
    T.canyonCoords(up, s, t);
    if (s < -22000) return in; // пассивный полёт по орбите
    const Vec3 along = normalize(T.canyonDir(s + 5, t) - T.canyonDir(s - 5, t));
    const Vec3 side = cross(up, along) * (dot(cross(up, along), T.canyonDir(s, t + 5) - T.canyonDir(s, t - 5)) > 0 ? 1.0 : -1.0);
    const double inside = smoothstep(-15000, 0, s);
    const double v = 155 + (cruise - 155) * inside;
    // До входа в ущелье держимся над холмами впереди.
    auto target = [&](double x) {
        double h = targetAltitude(x, floorClear);
        if (x < 9000)
            for (double a = 0; a <= 3200; a += 400) h = std::max(h, T.height(T.canyonDir(x + a, Terrain::canyonCenter(x + a) * inside), 1500) + floorClear + 80);
        return h;
    };
    const double h0 = target(s), h1 = target(s + 20);
    const double alt = sim.altitude();
    Vec3 want = along * v + up * (clampd((h1 - h0) / 20, -0.5, 0.5) * v + 0.25 * (h0 - alt)) +
                side * (Terrain::canyonCenterSlope(s) * v * inside + 0.25 * (Terrain::canyonCenter(s) * inside - t));
    const Vec3 vel = b.toFixed(sim.surfVel(), sim.t);
    const double r = length(sim.s.r);
    Vec3 acc = (want - vel) * 1.2 + up * (b.mu / (r * r) - dot(vel, vel) / r);
    const Vec3 local = sim.q.conj().rotate(b.toInertial(acc, sim.t));
    in.rcs = clampLength(local / (sim.ship.rcsAccelG * G0 * (sim.ship.dryMass + sim.ship.propellant) / sim.mass()), 1);
    return in;
}
} // namespace sim
