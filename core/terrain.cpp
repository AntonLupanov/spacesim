#include "terrain.h"

namespace sim {
static inline uint32_t hash3(int x, int y, int z, uint32_t s) {
    uint32_t h = s * 0x9E3779B1u ^ uint32_t(x) * 0x85EBCA77u ^ uint32_t(y) * 0xC2B2AE3Du ^ uint32_t(z) * 0x27D4EB2Fu;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}
static inline double grad(uint32_t h, double x, double y, double z) {
    switch (h & 15) {
        case 0: case 12: return x + y; case 1: case 13: return -x + y; case 2: return x - y; case 3: return -x - y;
        case 4: return x + z; case 5: return -x + z; case 6: return x - z; case 7: return -x - z;
        case 8: return y + z; case 9: case 14: return -y + z; case 10: return y - z; default: return -y - z;
    }
}
static double noise(const Vec3& p, uint32_t s) { // шум Перлина, примерно [-1, 1]
    double fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
    int X = int(fx), Y = int(fy), Z = int(fz);
    double x = p.x - fx, y = p.y - fy, z = p.z - fz;
    auto q = [](double t) { return t * t * t * (t * (t * 6 - 15) + 10); };
    double u = q(x), v = q(y), w = q(z);
    auto L = [](double a, double b, double t) { return a + (b - a) * t; };
    auto g = [&](int i, int j, int k) { return grad(hash3(X + i, Y + j, Z + k, s), x - i, y - j, z - k); };
    return L(L(L(g(0, 0, 0), g(1, 0, 0), u), L(g(0, 1, 0), g(1, 1, 0), u), v),
             L(L(g(0, 0, 1), g(1, 0, 1), u), L(g(0, 1, 1), g(1, 1, 1), u), v), w);
}
static double fbm(const Vec3& p, double wave, double minWave, int oct, uint32_t s) {
    double a = 1, sum = 0;
    for (int i = 0; i < oct && wave >= minWave; ++i, wave *= 0.5, a *= 0.5) sum += a * noise(p / wave, s + i);
    return sum;
}
static double ridged(const Vec3& p, double wave, double minWave, int oct, uint32_t s) {
    double a = 0.5, sum = 0, w = 1;
    for (int i = 0; i < oct && wave >= minWave; ++i, wave *= 0.48, a *= 0.5) {
        double n = 1 - std::fabs(noise(p / wave, s + i));
        n *= n * w;
        w = clampd(n * 1.8, 0, 1);
        sum += a * n;
    }
    return sum;
}
static double craters(const Vec3& p, double cell, uint32_t s) {
    Vec3 q = p / cell;
    int X = int(std::floor(q.x - 0.5)), Y = int(std::floor(q.y - 0.5)), Z = int(std::floor(q.z - 0.5));
    double sum = 0;
    for (int i = 0; i < 2; ++i) for (int j = 0; j < 2; ++j) for (int k = 0; k < 2; ++k) {
        uint32_t h = hash3(X + i, Y + j, Z + k, s);
        if ((h & 7) > 2) continue;
        // Радиус кратера <= 0.3 ячейки, вал до 1.5 радиуса: влияние не выходит за соседние ячейки.
        double jx = 0.5 + ((h >> 3 & 255) / 255.0 - 0.5) * 0.1, jy = 0.5 + ((h >> 11 & 255) / 255.0 - 0.5) * 0.1,
               jz = 0.5 + ((h >> 19 & 255) / 255.0 - 0.5) * 0.1, rad = 0.16 + 0.14 * ((h >> 27) / 31.0);
        double d = length(q - Vec3{X + i + jx, Y + j + jy, Z + k + jz}) / rad;
        if (d >= 1.5) continue;
        double prof = d < 1 ? (d * d - 1) * 0.22 + 0.05 * d * d : 0.05 * (1 - smoothstep(1, 1.5, d));
        sum += prof * rad * cell;
    }
    return sum;
}

Terrain::Terrain(double radius, uint32_t sd) : R(radius), seed(sd * 1000) {
    // Ущелье идёт в сторону Сатурна (он всегда в направлении -X осей спутника), и планета встаёт впереди над стенами.
    cA = normalize({-0.3, 0.18, 0.93});
    cN = normalize(cross(cA, Vec3{-0.9, 0.3, -0.3}));
    cB = cross(cN, cA);
}
void Terrain::canyonCoords(const Vec3& d, double& s, double& t) const {
    s = std::atan2(dot(d, cB), dot(d, cA)) * R;
    t = std::asin(clampd(dot(d, cN), -1, 1)) * R;
}
Vec3 Terrain::canyonDir(double s, double t) const {
    double a = s / R, b = t / R;
    return (cA * std::cos(a) + cB * std::sin(a)) * std::cos(b) + cN * std::sin(b);
}
double Terrain::canyonCenter(double s) { return 900 * std::sin(s / 4200) + 500 * std::sin(s / 1700 + 1.3); }
double Terrain::canyonCenterSlope(double s) {
    return 900.0 / 4200 * std::cos(s / 4200) + 500.0 / 1700 * std::cos(s / 1700 + 1.3);
}

double Terrain::height(const Vec3& d, double mw) const {
    const Vec3 p = d * R;
    double h = 500 * fbm(p, 24000, mw, 5, seed + 1);
    double m = smoothstep(0.0, 0.45, noise(p / 16000, seed + 20));
    if (m > 0) h += 2400 * m * ridged(p, 7000, mw, 7, seed + 30);
    if (mw < 6000) h += craters(p, 14000, seed + 50);
    if (mw < 1800) h += craters(p, 4300, seed + 51);
    if (mw < 500) h += craters(p, 1100, seed + 52);

    double s, t;
    canyonCoords(d, s, t);
    const double ends = smoothstep(0, 6000, s) * (1 - smoothstep(canyonLength - 6000, canyonLength, s));
    if (ends > 0 && std::fabs(t) < 4500) {
        double sl = canyonCenterSlope(s);
        double dist = std::fabs(t - canyonCenter(s)) / std::sqrt(1 + sl * sl);
        dist += 90 * fbm(p, 900, mw, 4, seed + 60); // неровные стены
        double wall = 1 - smoothstep(canyonFloorHalf, canyonRimHalf, dist);
        double k = wall * 5; // уступы
        double fl = std::floor(k);
        k = (fl + smoothstep(0.15, 0.85, k - fl)) / 5;
        wall = wall * 0.45 + k * 0.55;
        double floorH = -canyonDepth + 60 * fbm(p, 1500, mw, 3, seed + 70);
        h += (floorH - h) * wall * ends;
    }
    h += 14 * fbm(p, 380, mw, 7, seed + 80);
    return h;
}
} // namespace sim
