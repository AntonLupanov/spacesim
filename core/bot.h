#pragma once
#include "sim.h"

namespace sim {
// Бот проходит весь тест сам: орбита -> снижение -> полёт по ущелью. Нужен для автотестов и демонстрации.
struct CanyonBot {
    double cruise = 90, floorClear = 320;
    Input control(const Sim& sim) const;
    static double targetAltitude(double s, double floorClear);
};
} // namespace sim
