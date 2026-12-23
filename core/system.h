#pragma once
#include "orbit.h"
#include <string>
#include <vector>

namespace sim {
struct Body {
    std::string name;
    int parent = -1;
    double mu = 0, radius = 0, soi = 1e300;
    double orbitR = 0, phase = 0; // круговая орбита в плоскости XZ
    double omega = 0;             // угловая скорость орбиты и вращения (спутники повёрнуты к Сатурну одной стороной)
    State relState(double t) const {
        double a = phase + omega * t;
        return {rotateY({orbitR, 0, 0}, a), rotateY({0, 0, -orbitR * omega}, a)};
    }
    double spin(double t) const { return phase + omega * t; }
    Vec3 toFixed(const Vec3& v, double t) const { return rotateY(v, -spin(t)); }
    Vec3 toInertial(const Vec3& v, double t) const { return rotateY(v, spin(t)); }
    // Скорость поверхности (вместе с вращением) в точке r инерциальной системы тела.
    Vec3 surfaceVel(const Vec3& r) const { return cross({0, omega, 0}, r); }
};

struct Scale { // 1 — реальные размеры, расстояния и гравитация
    double distance = 1, moonRadius = 1, moonGravity = 1, titanGravity = 1;
};
enum BodyId { SATURN, MIMAS, ENCELADUS, TETHYS, DIONE, RHEA, TITAN };
std::vector<Body> makeSaturnSystem(const Scale& s = {});
} // namespace sim
