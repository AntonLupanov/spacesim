#include "sim.h"

namespace sim {
Sim::Sim(std::shared_ptr<Terrain> shared) : bodies(makeSaturnSystem()) {
    terrain = shared ? shared : std::make_shared<Terrain>(bodies[ENCELADUS].radius);
    startCanyonApproach();
}

double Sim::groundHeight(const Vec3& r, double time) const {
    if (body != ENCELADUS) return 0;
    return terrain->height(normalize(cur().toFixed(r, time)));
}

void Sim::startCanyonApproach(double sAlong, double alt) {
    body = ENCELADUS;
    const Body& b = cur();
    const double r = b.radius + alt;
    Vec3 p = b.toInertial(terrain->canyonDir(sAlong, 0), t), p2 = b.toInertial(terrain->canyonDir(sAlong + 10, 0), t);
    Vec3 dir = normalize(p2 - p * dot(p2, p));
    s = {p * r, dir * std::sqrt(b.mu / r)};
    q = Quat::lookAlong(dir, p);
    w = {};
    propellant = ship.propellant;
    status = Status::Flying;
}
void Sim::startOrbit(int id, double alt) {
    body = id;
    const Body& b = cur();
    const double r = b.radius + alt;
    s = {{r, 0, 0}, {0, 0, -std::sqrt(b.mu / r)}};
    q = Quat::lookAlong(s.v, s.r);
    w = {};
    propellant = ship.propellant;
    status = Status::Flying;
}

double Sim::maxWarp(const Input& in) const {
    if (status != Status::Flying) return status == Status::Landed ? 100000 : 1;
    if (in.throttle > 0 || length(in.rcs) > 0) return 4;
    const double c = clearance();
    if (body == ENCELADUS && c < 1500) return 4;
    if (body == ENCELADUS && c < 6000) return 50;
    return 100000;
}

void Sim::rotateShip(double dt, const Input& in) {
    Vec3 target = {in.stick.x * ship.maxRate, in.stick.y * ship.maxRate, in.stick.z * ship.maxRate * 1.6};
    bool control = in.damp || length(in.stick) > 1e-6;
    if (in.hold != Hold::None && length(in.stick) < 1e-6) {
        Vec3 v = in.surfaceFrame ? surfVel() : s.v;
        Vec3 want = in.hold == Hold::Face ? normalize(in.face) : in.hold == Hold::Up ? normalize(s.r) : normalize(v) * (in.hold == Hold::Retrograde ? -1.0 : 1.0);
        if (length(want) > 0.5) {
            Vec3 local = q.conj().rotate(want); // куда нужно смотреть в осях корабля
            Vec3 axis = cross({0, 0, -1}, local);
            double sn = length(axis), ang = std::atan2(sn, -local.z);
            axis = sn > 1e-9 ? axis / sn : Vec3{1, 0, 0};
            // Скорость, с которой ещё можно вовремя остановиться.
            double rate = std::min({ship.maxRate, std::sqrt(2 * ship.angAccel * 0.6 * ang), ang * 4});
            target = axis * rate;
            control = true;
        }
    }
    if (control) w += clampLength(target - w, ship.angAccel * dt);
    double a = length(w) * dt;
    if (a > 1e-12) q = (q * Quat::axisAngle(normalize(w), a)).normalized();
}

void Sim::checkSoi() {
    if (cur().parent >= 0 && length(s.r) > cur().soi) {
        State b = cur().relState(t);
        s = {s.r + b.r, s.v + b.v};
        body = cur().parent;
    } else if (cur().parent < 0) {
        for (size_t i = 1; i < bodies.size(); ++i) {
            State b = bodies[i].relState(t);
            if (length(s.r - b.r) < bodies[i].soi * 0.999) {
                s = {s.r - b.r, s.v - b.v};
                body = int(i);
                break;
            }
        }
    }
}

bool Sim::checkGround() {
    // Дёшево отсекаем случаи, когда до поверхности заведомо далеко.
    if (altitude() > (body == ENCELADUS ? 6000 : ship.contactHeight)) return false;
    double c = clearance();
    if (c > ship.contactHeight) return false;
    const Body& b = cur();
    Vec3 up = normalize(s.r), v = surfVel();
    double vv = dot(v, up), vh = length(v - up * vv);
    impactSpeed = length(v);
    bool upright = dot(q.rotate({0, 1, 0}), up) > 0.85;
    s.r = up * (length(s.r) - c + ship.contactHeight);
    s.v = b.surfaceVel(s.r);
    w = {};
    status = body != SATURN && -vv <= ship.landMaxV && vh <= ship.landMaxH && upright ? Status::Landed : Status::Crashed;
    landedFixed = b.toFixed(s.r, t);
    landedQ = Quat::axisAngle({0, 1, 0}, -b.spin(t)) * q;
    return true;
}

void Sim::step(double dt, const Input& in) {
    feltG = 0;
    if (status == Status::Crashed) return;
    const double throttle = propellant > 0 ? clampd(in.throttle, 0, 1) : 0;
    const Vec3 rcs = propellant > 0 ? clampLength(in.rcs, 1) : Vec3{};
    const double fMain = ship.maxAccelG * G0 * (ship.dryMass + ship.propellant) * throttle;
    const double fRcs = ship.rcsAccelG * G0 * (ship.dryMass + ship.propellant);
    const Vec3 localForce = Vec3{0, 0, -fMain} + rcs * fRcs;
    const bool thrust = length(localForce) > 0;

    if (status == Status::Landed) {
        const Vec3 up = normalize(s.r);
        const double g = cur().mu / dot(s.r, s.r);
        if (!thrust || dot(q.rotate(localForce), up) / mass() <= g) {
            t += dt;
            s.r = cur().toInertial(landedFixed, t);
            s.v = cur().surfaceVel(s.r);
            q = (Quat::axisAngle({0, 1, 0}, cur().spin(t)) * landedQ).normalized();
            return;
        }
        status = Status::Flying;
        s.r += up * 0.05;
    }

    double left = dt;
    while (left > 1e-9 && status == Status::Flying) {
        double h = left;
        if (thrust) {
            h = std::min(h, 1.0 / 60);
        } else {
            // Без тяги шаг точен при любой длине; ограничиваем его только ради рельефа, границ сфер и поворота.
            const double c = altitude() - 6000, v = length(s.v) + 1;
            h = std::min(h, std::max(c > 0 ? 0.3 * c / v : 0.0, std::min(0.25, 5.0 / v)));
            if (length(w) > 1e-4 || length(in.stick) > 1e-6) h = std::min(h, 0.05);
        }
        rotateShip(h, in);
        if (thrust) {
            // Половина тяги — свободный полёт — половина тяги: без тяги схема совпадает с точной орбитой.
            Vec3 a = q.rotate(localForce) / mass();
            s.v += a * (h / 2);
            s = propagate(cur().mu, s, h);
            s.v += a * (h / 2);
            propellant = std::max(0.0, propellant - length(localForce) / ship.exhaust * h);
            feltG = length(a) / G0;
        } else {
            s = propagate(cur().mu, s, h);
        }
        t += h;
        left -= h;
        checkSoi();
        checkGround();
    }
}

bool Sim::forecast(double maxTime, int maxPoints, std::vector<Vec3>& out, double& impactTime) const {
    out.clear();
    impactTime = -1;
    const Body& b = cur();
    double tt = 0;
    const double base = maxTime / maxPoints;
    State p = s;
    for (int i = 0; i < maxPoints && tt < maxTime; ++i) {
        out.push_back(b.toFixed(p.r, t + tt));
        double c = length(p.r) - b.radius;
        if (c < 6000) c -= groundHeight(p.r, t + tt);
        if (c <= 0) {
            impactTime = tt;
            return true;
        }
        tt += clampd(c / (length(p.v) + 1) * 0.5, 0.4, base);
        p = propagate(b.mu, s, tt);
    }
    return false;
}
} // namespace sim
