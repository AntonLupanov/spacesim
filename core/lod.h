#pragma once
#include "terrain.h"
#include <vector>

namespace sim {
// Участок сферы: грань куба, уровень и координаты в квадродереве.
struct PatchKey {
    int face = 0, level = 0, x = 0, y = 0;
    uint64_t id() const { return uint64_t(face) << 60 | uint64_t(level) << 54 | uint64_t(x) << 27 | uint64_t(y); }
    PatchKey child(int i) const { return {face, level + 1, x * 2 + (i & 1), y * 2 + (i >> 1)}; }
    PatchKey parent() const { return level ? PatchKey{face, level - 1, x >> 1, y >> 1} : *this; }
};
struct Rock {
    Vec3 pos; // относительно центра участка
    float size, yaw, tilt, stretch;
};
struct PatchMesh {
    static constexpr int N = 32;       // клеток по стороне
    static constexpr int T = 128;      // точек карты нормалей по стороне
    static constexpr int ROCK_LEVEL = 11; // камни живут на участках этого уровня (около 190 м)
    Vec3 center;                       // в осях спутника, м
    std::vector<float> pos, nrm;       // по 3 числа на вершину, относительно center
    std::vector<float> morph, morph2;  // сдвиги вершины до формы родителя и от неё до формы деда: по ним идёт плавный переход
    std::vector<float> steep;          // по 3 числа: крутизна для своей формы, родителя и деда; от неё зависит, лёд это или снег
    std::vector<uint16_t> nmap;        // T*T пар half-float: нормаль в осях грани, октаэдрическая запись
    std::vector<Rock> rocks;
    double radius = 0, maxMorph = 0;
};
Vec3 patchDir(const PatchKey& k, double u, double v); // u,v в [0..1]
void faceAxes(int face, Vec3& a, Vec3& b, Vec3& n);   // оси грани: вдоль u, вдоль v, наружу
double patchSize(const PatchKey& k, double R);        // длина стороны, м
PatchMesh buildPatch(const Terrain& t, const PatchKey& k);
const std::vector<int>& patchIndices(); // общие для всех участков, вместе с «юбкой» против щелей
const std::vector<float>& patchUVs();
} // namespace sim
