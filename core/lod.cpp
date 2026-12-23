#include "lod.h"

namespace sim {
Vec3 patchDir(const PatchKey& k, double u, double v) {
    const double n = std::ldexp(1.0, -k.level);
    const double a = std::tan(((k.x + u) * n * 2 - 1) * PI / 4), b = std::tan(((k.y + v) * n * 2 - 1) * PI / 4);
    Vec3 p;
    switch (k.face) { // везде (a, b, наружу) — правая тройка
        case 0: p = {1, b, -a}; break;
        case 1: p = {-1, b, a}; break;
        case 2: p = {a, 1, -b}; break;
        case 3: p = {a, -1, b}; break;
        case 4: p = {a, b, 1}; break;
        default: p = {-a, b, -1}; break;
    }
    return normalize(p);
}
double patchSize(const PatchKey& k, double R) { return R * PI / 2 * std::ldexp(1.0, -k.level); }

PatchMesh buildPatch(const Terrain& t, const PatchKey& k) {
    constexpr int N = PatchMesh::N, W = N + 3; // сетка с каймой в одну клетку для нормалей
    PatchMesh m;
    const double cell = patchSize(k, t.radius()) / N;
    std::vector<Vec3> g(W * W);
    for (int j = 0; j < W; ++j)
        for (int i = 0; i < W; ++i) {
            Vec3 d = patchDir(k, double(i - 1) / N, double(j - 1) / N);
            g[j * W + i] = d * (t.radius() + t.height(d, cell * 2));
        }
    m.center = g[(N / 2 + 1) * W + N / 2 + 1];
    auto put = [](std::vector<float>& a, const Vec3& v) {
        a.push_back(float(v.x)); a.push_back(float(v.y)); a.push_back(float(v.z));
    };
    auto normal = [&](int i, int j) {
        return normalize(cross(g[j * W + i + 1] - g[j * W + i - 1], g[(j + 1) * W + i] - g[(j - 1) * W + i]));
    };
    for (int j = 1; j <= N + 1; ++j)
        for (int i = 1; i <= N + 1; ++i) {
            Vec3 p = g[j * W + i] - m.center;
            m.radius = std::max(m.radius, length(p));
            put(m.pos, p);
            put(m.nrm, normal(i, j));
        }
    // «Юбка»: край, опущенный вниз, закрывает щели между соседями разной детальности.
    const double drop = cell * 3 + 2;
    for (int e = 0; e < 4; ++e)
        for (int q = 0; q <= N; ++q) {
            int i = (e == 0 || e == 1) ? q : (e == 2 ? 0 : N), j = (e == 2 || e == 3) ? q : (e == 0 ? 0 : N);
            const Vec3& p = g[(j + 1) * W + i + 1];
            const Vec3 nr = normal(i + 1, j + 1); // против нормали: на отвесной стене «вниз» торчало бы наружу
            put(m.pos, p - m.center - nr * drop);
            put(m.nrm, nr);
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
} // namespace sim
