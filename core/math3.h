#pragma once
// Векторы и кватернионы двойной точности. Оси как в Godot: +Y вверх, корабль смотрит в -Z.
#include <algorithm>
#include <cmath>

namespace sim {
constexpr double PI = 3.14159265358979323846;
constexpr double G0 = 9.80665;

struct Vec3 {
    double x = 0, y = 0, z = 0;
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(double s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(const Vec3& o) { return *this = *this + o; }
    Vec3& operator-=(const Vec3& o) { return *this = *this - o; }
};
inline double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline double length(const Vec3& a) { return std::sqrt(dot(a, a)); }
inline Vec3 normalize(const Vec3& a) {
    double l = length(a);
    return l > 1e-300 ? a / l : Vec3{0, 0, 0};
}
inline Vec3 clampLength(const Vec3& a, double m) {
    double l = length(a);
    return l > m ? a * (m / l) : a;
}
inline double clampd(double v, double a, double b) { return std::max(a, std::min(b, v)); }
inline double smoothstep(double a, double b, double x) {
    double t = clampd((x - a) / (b - a), 0, 1);
    return t * t * (3 - 2 * t);
}
// Поворот вокруг +Y (правый винт).
inline Vec3 rotateY(const Vec3& v, double a) {
    double c = std::cos(a), s = std::sin(a);
    return {c * v.x + s * v.z, v.y, -s * v.x + c * v.z};
}

struct Quat {
    double x = 0, y = 0, z = 0, w = 1;
    Quat operator*(const Quat& b) const {
        return {w * b.x + x * b.w + y * b.z - z * b.y, w * b.y - x * b.z + y * b.w + z * b.x,
                w * b.z + x * b.y - y * b.x + z * b.w, w * b.w - x * b.x - y * b.y - z * b.z};
    }
    Quat conj() const { return {-x, -y, -z, w}; }
    Quat normalized() const {
        double l = std::sqrt(x * x + y * y + z * z + w * w);
        return {x / l, y / l, z / l, w / l};
    }
    Vec3 rotate(const Vec3& v) const {
        Vec3 u{x, y, z};
        Vec3 t = cross(u, v) * 2.0;
        return v + t * w + cross(u, t);
    }
    static Quat axisAngle(const Vec3& axis, double a) {
        double s = std::sin(a / 2);
        return {axis.x * s, axis.y * s, axis.z * s, std::cos(a / 2)};
    }
    // Ориентация, при которой -Z смотрит вдоль fwd, а +Y ближе всего к up.
    static Quat lookAlong(const Vec3& fwd, const Vec3& up) {
        Vec3 bz = -normalize(fwd), bx = normalize(cross(up, bz)), by = cross(bz, bx);
        double m00 = bx.x, m11 = by.y, m22 = bz.z, tr = m00 + m11 + m22;
        Quat q;
        if (tr > 0) {
            double s = std::sqrt(tr + 1) * 2;
            q = {(by.z - bz.y) / s, (bz.x - bx.z) / s, (bx.y - by.x) / s, s / 4};
        } else if (m00 > m11 && m00 > m22) {
            double s = std::sqrt(1 + m00 - m11 - m22) * 2;
            q = {s / 4, (by.x + bx.y) / s, (bz.x + bx.z) / s, (by.z - bz.y) / s};
        } else if (m11 > m22) {
            double s = std::sqrt(1 + m11 - m00 - m22) * 2;
            q = {(by.x + bx.y) / s, s / 4, (bz.y + by.z) / s, (bz.x - bx.z) / s};
        } else {
            double s = std::sqrt(1 + m22 - m00 - m11) * 2;
            q = {(bz.x + bx.z) / s, (bz.y + by.z) / s, s / 4, (bx.y - by.x) / s};
        }
        return q.normalized();
    }
};
} // namespace sim
