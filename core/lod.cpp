#include "lod.h"
#include <cstring>

namespace sim {
void faceAxes(int f, Vec3& a, Vec3& b, Vec3& n) { // везде (a, b, n) — правая тройка
    static const Vec3 A[6] = {{0, 0, -1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {1, 0, 0}, {-1, 0, 0}};
    static const Vec3 B[6] = {{0, 1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}};
    static const Vec3 C[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    a = A[f]; b = B[f]; n = C[f];
}
static double warp(int cell, double u, double inv) { return std::tan(((cell + u) * inv * 2 - 1) * PI / 4); }
Vec3 patchDir(const PatchKey& k, double u, double v) {
    const double inv = std::ldexp(1.0, -k.level);
    Vec3 a, b, n;
    faceAxes(k.face, a, b, n);
    return normalize(a * warp(k.x, u, inv) + b * warp(k.y, v, inv) + n);
}
double patchSize(const PatchKey& k, double R) { return R * PI / 2 * std::ldexp(1.0, -k.level); }

static uint16_t toHalf(float f) {
    uint32_t x;
    std::memcpy(&x, &f, 4);
    uint32_t s = x >> 16 & 0x8000;
    int e = int(x >> 23 & 255) - 112;
    if (e <= 0) return uint16_t(s);
    return uint16_t(s | uint32_t(e) << 10 | (x >> 13 & 1023));
}
static uint32_t hash2(uint32_t a, uint32_t b) {
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 13; h *= 0x297A2D39u;
    return h ^ h >> 16;
}

PatchMesh buildPatch(const Terrain& t, const PatchKey& k) {
    constexpr int N = PatchMesh::N, W = N + 3, V = N + 1, T = PatchMesh::T;
    PatchMesh m;
    const double inv = std::ldexp(1.0, -k.level), size = patchSize(k, t.radius()), cell = size / N;
    Vec3 fa, fb, fn;
    faceAxes(k.face, fa, fb, fn);
    auto dirs = [&](int cells, int count, double off, const PatchKey& kk) { // tan один раз на строку
        std::vector<double> r(count * 2);
        const double in = std::ldexp(1.0, -kk.level);
        for (int i = 0; i < count; ++i) {
            r[i] = warp(kk.x, (i - 1 + off) / cells, in);
            r[count + i] = warp(kk.y, (i - 1 + off) / cells, in);
        }
        return r;
    };
    auto surf = [&](double a, double b, double mw) {
        Vec3 d = normalize(fa * a + fb * b + fn);
        return d * (t.radius() + t.height(d, mw));
    };
    auto fill = [&](std::vector<Vec3>& out, const std::vector<double>& ab, int w, double mw) {
        std::vector<Vec3> d(w);
        std::vector<double> hh(w);
        for (int j = 0; j < w; ++j) {
            for (int i = 0; i < w; ++i) d[i] = normalize(fa * ab[i] + fb * ab[w + j] + fn);
            t.heights(d.data(), hh.data(), w, mw);
            for (int i = 0; i < w; ++i) out[j * w + i] = d[i] * (t.radius() + hh[i]);
        }
    };
    std::vector<Vec3> g(W * W); // сетка с каймой в одну клетку для нормалей
    auto ax = dirs(N, W, 0, k);
    fill(g, ax, W, cell * 2);
    m.center = g[(N / 2 + 1) * W + N / 2 + 1];

    // Крутизна для выбора материала сглажена одинаково на всех уровнях: иначе граница льда и снега прыгает при смене уровня.
    auto steepness = [&](const PatchKey& kk, int from, int fromY, int count, double kcell) {
        std::vector<double> ab(count * 2 + 4);
        const int w = count + 2;
        const double in = std::ldexp(1.0, -kk.level);
        for (int i = 0; i < w; ++i) {
            ab[i] = warp(kk.x, double(from + i - 1) / N, in);
            ab[w + i] = warp(kk.y, double(fromY + i - 1) / N, in);
        }
        std::vector<Vec3> q(w * w);
        fill(q, ab, w, std::max(kcell * 2, 120.0));
        std::vector<double> r(count * count);
        for (int j = 0; j < count; ++j)
            for (int i = 0; i < count; ++i) {
                const int c = (j + 1) * w + i + 1;
                r[j * count + i] = 1 - dot(normalize(cross(q[c + 1] - q[c - 1], q[c + w] - q[c - w])), normalize(q[c]));
            }
        return r;
    };
    // Та же область в сетках родителя (up = 1) и деда (up = 2).
    struct Coarse {
        int step = 0, side = 0;
        std::vector<Vec3> p;
        std::vector<double> st;
    } up1, up2;
    auto coarse = [&](int up) {
        Coarse c;
        const PatchKey kk{k.face, k.level - up, k.x >> up, k.y >> up};
        c.step = 1 << up;
        c.side = N / c.step + 1;
        const int x0 = (k.x & (c.step - 1)) * N / c.step, y0 = (k.y & (c.step - 1)) * N / c.step;
        std::vector<double> ab(c.side * 2);
        const double in = std::ldexp(1.0, -kk.level);
        for (int i = 0; i < c.side; ++i) {
            ab[i] = warp(kk.x, double(i + x0) / N, in);
            ab[c.side + i] = warp(kk.y, double(i + y0) / N, in);
        }
        c.p.resize(c.side * c.side);
        fill(c.p, ab, c.side, cell * c.step * 2);
        c.st = steepness(kk, x0, y0, c.side, cell * c.step);
        return c;
    };
    if (k.level >= 1) up1 = coarse(1);
    if (k.level >= 2) up2 = coarse(2);
    // Значение на грубой сетке в вершине (i, j). Диагональ треугольников идёт из (i,j) в (i+1,j+1).
    auto on = [&](const Coarse& c, const auto& v, int i, int j) {
        const int x = std::min(i / c.step, c.side - 2), y = std::min(j / c.step, c.side - 2);
        const double fx = double(i - x * c.step) / c.step, fy = double(j - y * c.step) / c.step;
        const auto &a = v[y * c.side + x], &e = v[(y + 1) * c.side + x + 1], &m = fx >= fy ? v[y * c.side + x + 1] : v[(y + 1) * c.side + x];
        return fx >= fy ? a * (1 - fx) + m * (fx - fy) + e * fy : a * (1 - fy) + m * (fy - fx) + e * fx;
    };
    const std::vector<double> st0 = steepness(k, 0, 0, N + 1, cell);
    auto put = [](std::vector<float>& a, const Vec3& v) {
        a.push_back(float(v.x)); a.push_back(float(v.y)); a.push_back(float(v.z));
    };
    auto normal = [&](int i, int j) {
        return normalize(cross(g[j * W + i + 1] - g[j * W + i - 1], g[(j + 1) * W + i] - g[(j - 1) * W + i]));
    };
    auto extra = [&](int i, int j) { // сдвиги и крутизна, общие для сетки и юбки
        const Vec3 p = g[(j + 1) * W + i + 1];
        const Vec3 p1 = k.level >= 1 ? on(up1, up1.p, i, j) : p, p2 = k.level >= 2 ? on(up2, up2.p, i, j) : p1;
        const double a = st0[j * V + i], b = k.level >= 1 ? on(up1, up1.st, i, j) : a, c = k.level >= 2 ? on(up2, up2.st, i, j) : b;
        put(m.morph, p1 - p);
        put(m.morph2, p2 - p1);
        put(m.steep, {a, b, c});
        m.maxMorph = std::max(m.maxMorph, length(p1 - p) + length(p2 - p1));
    };
    m.pos.reserve((V * V + 4 * V) * 3);
    for (int j = 0; j < V; ++j)
        for (int i = 0; i < V; ++i) {
            const Vec3 p = g[(j + 1) * W + i + 1] - m.center;
            m.radius = std::max(m.radius, length(p));
            put(m.pos, p);
            put(m.nrm, normal(i + 1, j + 1));
            extra(i, j);
        }
    // «Юбка»: край, опущенный вглубь, закрывает щели между соседями разной детальности.
    const double drop = cell * 2.5 + 1;
    for (int e = 0; e < 4; ++e)
        for (int q = 0; q <= N; ++q) {
            int i = (e == 0 || e == 1) ? q : (e == 2 ? 0 : N), j = (e == 2 || e == 3) ? q : (e == 0 ? 0 : N);
            const Vec3 nr = normal(i + 1, j + 1); // против нормали: на отвесной стене «вниз» торчало бы наружу
            put(m.pos, g[(j + 1) * W + i + 1] - m.center - nr * drop);
            put(m.nrm, nr);
            extra(i, j);
        }

    // Карта нормалей вчетверо подробнее сетки: светотень видна там, где лишние треугольники не нужны.
    constexpr int TW = T + 2;
    const double texel = size / (T - 1);
    auto tx = dirs(T - 1, TW, 0, k);
    std::vector<Vec3> h(TW * TW);
    fill(h, tx, TW, texel * 2);
    m.nmap.resize(T * T * 2);
    for (int j = 0; j < T; ++j)
        for (int i = 0; i < T; ++i) {
            const int c = (j + 1) * TW + i + 1;
            const Vec3 n = cross(h[c + 1] - h[c - 1], h[c + TW] - h[c - TW]);
            double x = dot(n, fa), y = dot(n, fb), z = dot(n, fn), s = std::fabs(x) + std::fabs(y) + std::fabs(z);
            x /= s; y /= s;
            if (z < 0) {
                double ox = (1 - std::fabs(y)) * (x < 0 ? -1 : 1), oy = (1 - std::fabs(x)) * (y < 0 ? -1 : 1);
                x = ox; y = oy;
            }
            m.nmap[(j * T + i) * 2] = toHalf(float(x));
            m.nmap[(j * T + i) * 2 + 1] = toHalf(float(y));
        }

    if (k.level == PatchMesh::ROCK_LEVEL) {
        const uint32_t base = hash2(uint32_t(k.face) << 24 ^ uint32_t(k.x), uint32_t(k.y));
        for (uint32_t i = 0; i < 70; ++i) {
            auto rnd = [&](uint32_t s) { return hash2(base + i * 16, s) / 4294967296.0; };
            const double u = rnd(1), v = rnd(2);
            const Vec3 a = surf(warp(k.x, u, inv), warp(k.y, v, inv), 0), up = normalize(a);
            const Vec3 ex = surf(warp(k.x, u + 0.01, inv), warp(k.y, v, inv), 0) - a,
                       ey = surf(warp(k.x, u, inv), warp(k.y, v + 0.01, inv), 0) - a;
            if (dot(normalize(cross(ex, ey)), up) < 0.8) continue; // на кручах камни не лежат
            const double sz = 0.35 * std::pow(1 - rnd(3) * 0.985, -0.75); // мелких много, крупных мало
            m.rocks.push_back({a - m.center - up * sz * 0.15, float(sz), float(rnd(4) * 2 * PI), float(rnd(5) - 0.5), float(rnd(6))});
        }
    }
    return m;
}

const std::vector<int>& patchIndices() {
    static const std::vector<int> idx = [] {
        constexpr int N = PatchMesh::N, V = N + 1;
        std::vector<int> r;
        auto quad = [&](int a, int b, int c, int d) { // против часовой, если смотреть снаружи
            for (int q : {a, b, c, a, c, d}) r.push_back(q);
        };
        for (int j = 0; j < N; ++j)
            for (int i = 0; i < N; ++i) quad(j * V + i, j * V + i + 1, (j + 1) * V + i + 1, (j + 1) * V + i);
        for (int e = 0; e < 4; ++e)
            for (int q = 0; q < N; ++q) {
                auto top = [&](int k) { return e == 0 ? k : e == 1 ? N * V + k : e == 2 ? k * V : k * V + N; };
                int s = V * V + e * V, a = top(q), b = top(q + 1), c = s + q + 1, d = s + q;
                if (e == 0 || e == 3) quad(d, c, b, a); else quad(a, b, c, d);
            }
        return r;
    }();
    return idx;
}
const std::vector<float>& patchUVs() {
    static const std::vector<float> uv = [] {
        constexpr int N = PatchMesh::N;
        std::vector<float> r;
        for (int j = 0; j <= N; ++j)
            for (int i = 0; i <= N; ++i) { r.push_back(float(i) / N); r.push_back(float(j) / N); }
        for (int e = 0; e < 4; ++e)
            for (int q = 0; q <= N; ++q) {
                r.push_back(float((e == 0 || e == 1) ? q : (e == 2 ? 0 : N)) / N);
                r.push_back(float((e == 2 || e == 3) ? q : (e == 0 ? 0 : N)) / N);
            }
        return r;
    }();
    return uv;
}
} // namespace sim
