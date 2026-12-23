#include "orbit.h"

namespace sim {
static void stumpff(double z, double& c, double& s) {
    if (std::fabs(z) < 1e-3) { // ряд: прямые формулы теряют точность около нуля
        c = 0.5 - z / 24 + z * z / 720 - z * z * z / 40320;
        s = 1.0 / 6 - z / 120 + z * z / 5040 - z * z * z / 362880;
    } else if (z > 0) {
        double q = std::sqrt(z);
        c = (1 - std::cos(q)) / z;
        s = (q - std::sin(q)) / (z * q);
    } else {
        double q = std::sqrt(-z);
        c = (std::cosh(q) - 1) / -z;
        s = (std::sinh(q) - q) / (-z * q);
    }
}

State propagate(double mu, const State& st, double dt) {
    if (dt == 0) return st;
    const double r0 = length(st.r), v2 = dot(st.v, st.v), sm = std::sqrt(mu);
    const double alpha = 2 / r0 - v2 / mu; // 1/a
    const double rv = dot(st.r, st.v) / sm;
    if (alpha > 1e-12) { // целые витки отбрасываем
        double T = 2 * PI / (sm * alpha * std::sqrt(alpha));
        dt = std::fmod(dt, T);
        if (dt == 0) return st;
    }
    // Время монотонно по chi, поэтому Ньютон с защитой делением отрезка сходится всегда.
    auto eval = [&](double x, double& r, double& c, double& s) {
        double z = alpha * x * x;
        stumpff(z, c, s);
        r = x * x * c + rv * x * (1 - z * s) + r0 * (1 - z * c);
        return (x * x * x * s + rv * x * x * c + r0 * x * (1 - z * s)) / sm;
    };
    double r, c, s, sign = dt > 0 ? 1 : -1;
    double lo = 0, hi = sign * sm * std::fabs(dt) / r0;
    for (int i = 0; i < 200 && (eval(hi, r, c, s) - dt) * sign < 0; ++i) { lo = hi; hi *= 1.6; }
    double x = (lo + hi) / 2;
    for (int i = 0; i < 100; ++i) {
        double f = eval(x, r, c, s) - dt;
        if (f * sign < 0) lo = x; else hi = x;
        double nx = x - f * sm / r;
        if (!((nx - lo) * sign > 0 && (hi - nx) * sign > 0)) nx = (lo + hi) / 2;
        bool done = std::fabs(nx - x) <= 1e-14 * std::fabs(x);
        x = nx;
        if (done) break;
    }
    eval(x, r, c, s);
    const double z = alpha * x * x;
    const double f = 1 - x * x * c / r0, g = dt - x * x * x * s / sm;
    State o;
    o.r = st.r * f + st.v * g;
    const double rn = length(o.r);
    const double fd = sm / (rn * r0) * x * (z * s - 1), gd = 1 - x * x * c / rn;
    o.v = st.r * fd + st.v * gd;
    return o;
}

OrbitInfo orbitInfo(double mu, const State& s) {
    OrbitInfo o;
    const double r = length(s.r), alpha = 2 / r - dot(s.v, s.v) / mu;
    const Vec3 h = cross(s.r, s.v), e = cross(s.v, h) / mu - s.r / r;
    o.ecc = length(e);
    const double p = dot(h, h) / mu;
    o.periapsis = p / (1 + o.ecc);
    if (alpha > 0 && o.ecc < 1) {
        o.apoapsis = p / (1 - o.ecc);
        o.period = 2 * PI / (std::sqrt(mu) * alpha * std::sqrt(alpha));
    } else {
        o.apoapsis = -1;
    }
    return o;
}
} // namespace sim
