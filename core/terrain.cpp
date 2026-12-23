#include "terrain.h"
#include <algorithm>
#include <cstdint>

namespace sim {
static inline uint32_t hash3(int x, int y, int z, uint32_t s) {
    uint32_t h = s * 0x9E3779B1u ^ uint32_t(x) * 0x85EBCA77u ^ uint32_t(y) * 0xC2B2AE3Du ^ uint32_t(z) * 0x27D4EB2Fu;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}
// Высоты считаются пачками: каждая октава шума — простой цикл по точкам, который компилятор
// превращает в векторные инструкции. Одиночная точка идёт тем же кодом, поэтому результат общий.
constexpr int B = 64;
struct Batch {
    int n;
    double x[B], y[B], z[B]; // м
};
static inline int ifloor(double v) { int i = int(v); return i - (v < i); }
static inline float quint(float t) { return t * t * t * (t * (t * 6 - 15) + 10); }
static inline float corner(uint32_t h0, float x, float y, float z) {
    h0 ^= h0 >> 15; h0 *= 0x2C1B3C6Du; h0 ^= h0 >> 13; h0 *= 0x297A2D39u;
    const int h = int(h0 >> 28);
    // Выбор одного из 12 направлений без ветвлений: только множители 0 и 1.
    const float hi = float(h >> 3), lo4 = float(((h >> 2) | (h >> 3)) & 1), ex = float((h >> 3) & (h >> 2) & ~h & 1);
    const float u = x + (y - x) * hi, e = z + (x - z) * ex, v = y + (e - y) * lo4;
    return u * float(1 - 2 * (h & 1)) + v * float(1 - (h & 2));
}
// Шум Перлина, примерно [-1, 1].
static void noise(const Batch& p, double wave, uint32_t s, float* out) {
    const double k = 1 / wave;
    const uint32_t hs = s * 0x9E3779B1u, KX = 0x85EBCA77u, KY = 0xC2B2AE3Du, KZ = 0x27D4EB2Fu;
    int IX[B], IY[B], IZ[B];
    float FX[B], FY[B], FZ[B];
    auto split = [&](const double* src, int* I, float* F) {
        for (int i = 0; i < p.n; ++i) {
            const double v = src[i] * k + 4194304.0; // сдвиг делает число положительным, и отбрасывание дроби равно floor
            I[i] = int(v);
            F[i] = float(v - I[i]);
        }
    };
    split(p.x, IX, FX);
    split(p.y, IY, FY);
    split(p.z, IZ, FZ);
    for (int i = 0; i < p.n; ++i) {
        const int X = IX[i], Y = IY[i], Z = IZ[i];
        const float x = FX[i], y = FY[i], z = FZ[i];
        const uint32_t x0 = uint32_t(X) * KX, x1 = x0 + KX, y0 = uint32_t(Y) * KY, y1 = y0 + KY, z0 = (uint32_t(Z) * KZ) ^ hs,
                       z1 = (uint32_t(Z) * KZ + KZ) ^ hs;
        const float u = quint(x), v = quint(y), w = quint(z);
        const float n0 = corner(x0 ^ y0 ^ z0, x, y, z), n1 = corner(x1 ^ y0 ^ z0, x - 1, y, z);
        const float n2 = corner(x0 ^ y1 ^ z0, x, y - 1, z), n3 = corner(x1 ^ y1 ^ z0, x - 1, y - 1, z);
        const float n4 = corner(x0 ^ y0 ^ z1, x, y, z - 1), n5 = corner(x1 ^ y0 ^ z1, x - 1, y, z - 1);
        const float n6 = corner(x0 ^ y1 ^ z1, x, y - 1, z - 1), n7 = corner(x1 ^ y1 ^ z1, x - 1, y - 1, z - 1);
        const float a0 = n0 + (n1 - n0) * u, a1 = n2 + (n3 - n2) * u, a2 = n4 + (n5 - n4) * u, a3 = n6 + (n7 - n6) * u;
        const float b0 = a0 + (a1 - a0) * v, b1 = a2 + (a3 - a2) * v;
        out[i] = b0 + (b1 - b0) * w;
    }
}
// Мельчайшая доступная волна входит не сразу, а в течение двух уровней детализации: меньше скачок формы.
static float appear(double wave, double minWave) {
    return minWave <= 0 ? 1.f : float(clampd(wave / minWave - 1, 0, 1));
}
static void fbm(const Batch& p, double wave, double minWave, int oct, uint32_t s, float* sum) {
    float n[B], a = 1;
    std::fill(sum, sum + p.n, 0.f);
    for (int i = 0; i < oct && wave >= minWave; ++i, wave *= 0.5, a *= 0.5f) {
        noise(p, wave, s + i, n);
        const float k = a * appear(wave, minWave);
        for (int j = 0; j < p.n; ++j) sum[j] += k * n[j];
    }
}
static void ridged(const Batch& p, double wave, double minWave, int oct, uint32_t s, float* sum) {
    float n[B], w[B], a = 0.5f;
    std::fill(sum, sum + p.n, 0.f);
    std::fill(w, w + p.n, 1.f);
    for (int i = 0; i < oct && wave >= minWave; ++i, wave *= 0.48, a *= 0.5f) {
        noise(p, wave, s + i, n);
        const float k = a * appear(wave, minWave);
        // Острый гребень скругляем до того, что видно на этом уровне: иначе склоны рябят точками и меняются при смене уровня.
        const float e = 0.02f + 0.3f * float(minWave / wave), e2 = e * e;
        for (int j = 0; j < p.n; ++j) {
            float r = 1 - std::sqrt(n[j] * n[j] + e2);
            r *= r * w[j];
            const float q = r * 1.8f;
            w[j] = q > 1 ? 1.f : q;
            sum[j] += k * r;
        }
    }
}
static void craters(const Batch& p, double cell, uint32_t s, double amp, double* out) {
    struct C { double x, y, z, rad; } list[8]; // соседние точки почти всегда в той же ячейке
    int cnt = 0, lx = INT32_MIN, ly = 0, lz = 0;
    for (int i = 0; i < p.n; ++i) {
        const double qx = p.x[i] / cell, qy = p.y[i] / cell, qz = p.z[i] / cell;
        const int X = ifloor(qx - 0.5), Y = ifloor(qy - 0.5), Z = ifloor(qz - 0.5);
        if (X != lx || Y != ly || Z != lz) {
            lx = X; ly = Y; lz = Z; cnt = 0;
            for (int c = 0; c < 8; ++c) {
                const int a = X + (c & 1), b = Y + (c >> 1 & 1), d = Z + (c >> 2);
                const uint32_t h = hash3(a, b, d, s);
                if ((h & 7) > 2) continue;
                // Радиус <= 0.3 ячейки, вал до 1.5 радиуса, сдвиг до 0.5: вместе < 1, хватает 8 соседних ячеек.
                list[cnt++] = {a + 0.5 + ((h >> 3 & 255) / 255.0 - 0.5), b + 0.5 + ((h >> 11 & 255) / 255.0 - 0.5),
                               d + 0.5 + ((h >> 19 & 255) / 255.0 - 0.5), 0.16 + 0.14 * ((h >> 27) / 31.0)};
            }
        }
        for (int c = 0; c < cnt; ++c) {
            const C& k = list[c];
            const double d2 = ((qx - k.x) * (qx - k.x) + (qy - k.y) * (qy - k.y) + (qz - k.z) * (qz - k.z)) / (k.rad * k.rad);
            if (d2 >= 2.25) continue;
            const double prof = d2 < 1 ? (d2 - 1) * 0.22 + 0.05 * d2 : 0.05 * (1 - smoothstep(1, 1.5, std::sqrt(d2)));
            out[i] += amp * prof * k.rad * cell;
        }
    }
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
    double h;
    heights(&d, &h, 1, mw);
    return h;
}

void Terrain::heights(const Vec3* dir, double* out, int count, double mw) const {
    for (; count > B; count -= B, dir += B, out += B) heights(dir, out, B, mw);
    Batch p;
    p.n = count;
    for (int i = 0; i < count; ++i) { p.x[i] = dir[i].x * R; p.y[i] = dir[i].y * R; p.z[i] = dir[i].z * R; }
    const int n = count;
    float f[B], g[B];
    fbm(p, 24000, mw, 5, seed + 1, f);
    for (int i = 0; i < n; ++i) out[i] = 500 * f[i];
    noise(p, 16000, seed + 20, g); // где стоят горы
    float top = 0;
    for (int i = 0; i < n; ++i) top = std::max(top, g[i]);
    if (top > 0) {
        ridged(p, 7000, mw, 8, seed + 30, f);
        for (int i = 0; i < n; ++i) out[i] += 2400 * smoothstep(0, 0.45, g[i]) * f[i];
    }
    const struct { double maxWave, cell, amp; } cr[] = {{6000, 14000, 1}, {1800, 4300, 1}, {500, 1100, 1}, {130, 310, 0.8}, {36, 87, 0.7}};
    for (int k = 0; k < 5; ++k) if (mw < cr[k].maxWave) craters(p, cr[k].cell, seed + 50 + k, cr[k].amp * appear(cr[k].maxWave, mw), out);

    // Ущелье. Стены считаем, только если до него достают хоть какие-то точки пачки.
    double s[B], t[B], ends[B], dist[B];
    bool any = false, wallNear = false;
    for (int i = 0; i < n; ++i) {
        ends[i] = 0;
        dist[i] = 1e9;
        const double side = dot(dir[i], cN) * R;
        if (std::fabs(side) > 4600 || dot(dir[i], cA) < 0) continue;
        canyonCoords(dir[i], s[i], t[i]);
        ends[i] = smoothstep(0, 6000, s[i]) * (1 - smoothstep(canyonLength - 6000, canyonLength, s[i]));
        if (ends[i] <= 0) continue;
        const double sl = canyonCenterSlope(s[i]);
        dist[i] = std::fabs(t[i] - canyonCenter(s[i])) / std::sqrt(1 + sl * sl);
        any = true;
        wallNear |= dist[i] < canyonRimHalf + 400;
    }
    if (any && wallNear) {
        float fl[B];
        fbm(p, 900, mw, 4, seed + 60, f);    // неровные стены
        ridged(p, 420, mw, 6, seed + 65, g); // рёбра и промоины
        fbm(p, 1500, mw, 3, seed + 70, fl);
        for (int i = 0; i < n; ++i) {
            if (ends[i] <= 0) continue;
            const double w = 1 - smoothstep(canyonFloorHalf, canyonRimHalf, dist[i] + 90 * f[i] + 110 * g[i] - 40);
            double k = w * 5; // уступы
            const double st = std::floor(k);
            k = (st + smoothstep(0.15, 0.85, k - st)) / 5;
            const double wall = w * 0.45 + k * 0.55;
            out[i] += (-canyonDepth + 60 * fl[i] - out[i]) * wall * ends[i];
        }
    }
    fbm(p, 380, mw, 8, seed + 80, f);
    for (int i = 0; i < n; ++i) out[i] += 14 * f[i];
}
} // namespace sim
