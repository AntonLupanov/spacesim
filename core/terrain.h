#pragma once
#include "math3.h"
#include <cstdint>

namespace sim {
// Рельеф спутника — чистая функция направления. Её используют и отрисовка, и столкновения,
// поэтому видимая поверхность и поверхность для физики совпадают.
class Terrain {
public:
    explicit Terrain(double radius, uint32_t seed = 1);
    // Высота над средним радиусом, м. minWave — отбросить детали мельче этой длины волны (для дальних участков).
    double height(const Vec3& unitDir, double minWave = 0) const;
    void heights(const Vec3* unitDirs, double* out, int count, double minWave) const; // то же для многих точек, быстрее
    double radius() const { return R; }

    // Тестовое ущелье: координаты вдоль (s) и поперёк (t) его дуги, м.
    void canyonCoords(const Vec3& unitDir, double& s, double& t) const;
    Vec3 canyonDir(double s, double t) const;
    static double canyonCenter(double s);      // поперечное смещение оси
    static double canyonCenterSlope(double s); // его производная
    static constexpr double canyonLength = 70000, canyonDepth = 1800, canyonFloorHalf = 260, canyonRimHalf = 950;

private:
    double R;
    uint32_t seed;
    Vec3 cA, cB, cN;
};
} // namespace sim
