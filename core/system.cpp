#include "system.h"

namespace sim {
std::vector<Body> makeSaturnSystem(const Scale& s) {
    struct Real { const char* n; double aKm, rKm, gm; }; // gm в км^3/с^2
    const Real real[] = {{"Мимас", 185539, 198.2, 2.503},  {"Энцелад", 238042, 252.1, 7.211},
                         {"Тефия", 294672, 531.1, 41.21},  {"Диона", 377415, 561.4, 73.116},
                         {"Рея", 527068, 763.8, 153.94},   {"Титан", 1221870, 2574.7, 8978.1}};
    std::vector<Body> out;
    Body sat;
    sat.name = "Сатурн";
    sat.radius = 60268e3 * s.distance;
    sat.mu = 3.7931e16 * s.distance * s.distance; // та же гравитация на поверхности
    sat.omega = 2 * PI / 38362.0;
    out.push_back(sat);
    int i = 0;
    for (const Real& r : real) {
        Body b;
        b.name = r.n;
        b.parent = 0;
        double g = r.gm * 1e9 / (r.rKm * r.rKm * 1e6) * (i == 5 ? s.titanGravity : s.moonGravity);
        b.radius = r.rKm * 1e3 * s.moonRadius;
        b.mu = g * b.radius * b.radius;
        b.orbitR = r.aKm * 1e3 * s.distance;
        b.omega = std::sqrt(sat.mu / (b.orbitR * b.orbitR * b.orbitR));
        b.phase = i * 1.1;
        b.soi = b.orbitR * std::pow(b.mu / sat.mu, 0.4);
        out.push_back(b);
        ++i;
    }
    return out;
}
} // namespace sim
