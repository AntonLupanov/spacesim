// Турнир тактик: каждый стиль боя против каждого, одинаковые корабли. Запуск: tactics [боёв на пару] [номер первой] [номер второй]
#include "../core/combat.h"
#include <cstdio>
#include <cstdlib>
using namespace sim;

static const char* NAMES[] = {"универсал", "снайпер", "ракетчик", "невидимка", "штурмовик", "снайпер с залпами", "противник из игры"};
constexpr int KINDS = 7;

static Pilot make(int kind, int side) {
    Pilot p(side);
    p.reaction = 1.5; // как у человека
    p.skill = 0.3;
    p.laserUse = 0.5;
    if (kind == 1) { // держится далеко, бьёт из рельсотрона, между выстрелами прячется
        p.standoff = 40000;
        p.gunRange = 55000;
        p.cannonRange = 0;
        p.launchRange = 30000;
        p.pause = 10;
    } else if (kind == 2) { // залпы по четыре с подсветкой радаром
        p.standoff = 20000;
        p.salvo = 4;
        p.launchEvery = 50;
        p.launchRange = 28000;
        p.radarShot = true;
    } else if (kind == 3) { // тихо подходит короткими рывками, стреляет в упор
        p.standoff = 2500;
        p.chase = true;
        p.burnTime = 4;
        p.pause = 25;
        p.cruise = 600;
        p.launchRange = 12000;
        p.salvo = 3;
        p.gunRange = 15000;
        p.cannonRange = 5000;
    } else if (kind == 4) { // идёт напролом под тягой, ракеты сбивает лазером
        p.standoff = 2000;
        p.chase = true;
        p.burnTime = 5;
        p.cruise = 700;
        p.gentle = 0.4;
        p.laserUse = 0.9;
        p.launchRange = 15000;
        p.salvo = 2;
        p.cannonRange = 6000;
    } else if (kind == 5) { // рельсотрон издалека, вблизи залпы с радаром
        p.standoff = 22000;
        p.gunRange = 55000;
        p.salvo = 4;
        p.launchEvery = 50;
        p.launchRange = 28000;
        p.radarShot = true;
        p.pause = 10;
    } else if (kind == 6) { // числа из game/config.json
        p.laserUse = 0.3;
    }
    return p;
}

int main(int argc, char** argv) {
    const int n = argc > 1 ? std::atoi(argv[1]) : 20;
    const int only0 = argc > 2 ? std::atoi(argv[2]) : -1, only1 = argc > 3 ? std::atoi(argv[3]) : -1;
    auto terrain = Sim().terrain;
    for (int a = 0; a < KINDS; ++a)
        for (int b = a + 1; b < KINDS; ++b) {
            if ((only0 >= 0 && a != only0) || (only1 >= 0 && b != only1)) continue;
            int win[2] = {}, draw = 0;
            double sum = 0, dv[2] = {}, near = 0;
            for (int k = 0; k < n; ++k) {
                const bool game = b == 6;
                const int swap = game ? 0 : k % 2; // стороны меняем: игрок и противник стартуют в разных условиях
                Sim s(terrain);
                s.startCanyonApproach(-40000 + 1500 * (k / 2 % 9), 5000 + 400 * (k / 2 % 7));
                CombatParams par;
                if (game) {
                    par.foeMissiles = 6;
                    par.foeDecoys = 4;
                }
                Combat c(s, par, uint32_t(k + 1));
                Pilot p0 = make(swap ? b : a, 0), p1 = make(swap ? a : b, 1);
                Input i0, i1;
                Command c0, c1;
                const double d0 = s.deltaV();
                double least = 1e9;
                while (!c.over() && c.t < 600) {
                    p0.control(c, 1 / 60.0, i0, c0);
                    p1.control(c, 1 / 60.0, i1, c1);
                    c.step(1 / 60.0, i0, c0, i1, c1);
                    least = std::min(least, length(s.s.r - c.enemy.s.r));
                }
                if (c.winner == 0 || c.winner == 1) ++win[c.winner ^ swap];
                else ++draw;
                sum += c.t;
                near += least / 1000;
                dv[swap] += d0 - s.deltaV();
                dv[1 - swap] += d0 - c.enemy.deltaV();
            }
            std::printf("%s — %s: %d : %d, без исхода %d; бой %.0f с, сошлись до %.0f км, потрачено %.1f и %.1f км/с\n", NAMES[a], NAMES[b], win[0], win[1], draw, sum / n, near / n, dv[0] / n / 1000, dv[1] / n / 1000);
            std::fflush(stdout);
        }
}
