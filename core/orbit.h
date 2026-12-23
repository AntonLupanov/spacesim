#pragma once
#include "math3.h"

namespace sim {
struct State {
    Vec3 r, v;
};
struct OrbitInfo {
    double periapsis = 0; // радиус, м
    double apoapsis = 0;  // радиус, м; < 0 — траектория не замкнута
    double ecc = 0;
    double period = 0; // с; 0 — не замкнута
};
// Точное движение по Кеплеру за время dt (эллипс, парабола, гипербола; dt любого знака).
State propagate(double mu, const State& s, double dt);
OrbitInfo orbitInfo(double mu, const State& s);
} // namespace sim
