#pragma once
#include "terrain.h"
#include <vector>

namespace sim {
// Участок сферы: грань куба, уровень и координаты в квадродереве.
struct PatchKey {
    int face = 0, level = 0, x = 0, y = 0;
    uint64_t id() const { return uint64_t(face) << 60 | uint64_t(level) << 54 | uint64_t(x) << 27 | uint64_t(y); }
    PatchKey child(int i) const { return {face, level + 1, x * 2 + (i & 1), y * 2 + (i >> 1)}; }
};
struct PatchMesh {
    static constexpr int N = 32; // клеток по стороне
    Vec3 center;                 // в осях спутника, м
    std::vector<float> pos, nrm; // по 3 числа на вершину, относительно center
    double radius = 0;           // описанная сфера
};
Vec3 patchDir(const PatchKey& k, double u, double v); // u,v в [0..1]
double patchSize(const PatchKey& k, double R);        // длина стороны, м
PatchMesh buildPatch(const Terrain& t, const PatchKey& k);
const std::vector<int>& patchIndices(); // общие для всех участков, вместе с «юбкой» против щелей
} // namespace sim
