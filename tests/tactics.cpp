// Турнир комплектов: каждый готовый набор против каждого. Запуск: tactics [боёв на пару] [номер первого] [номер второго] [уровень первого] [уровень второго]
#include "../core/combat.h"
#include <cstdio>
#include <cstdlib>
using namespace sim;

int main(int argc, char** argv) {
    const int n = argc > 1 ? std::atoi(argv[1]) : 20;
    const int only0 = argc > 2 ? std::atoi(argv[2]) : -1, only1 = argc > 3 ? std::atoi(argv[3]) : -1;
    const int level[2] = {argc > 4 ? std::atoi(argv[4]) : 0, argc > 5 ? std::atoi(argv[5]) : 0};
    const auto& sets = presets();
    auto terrain = Sim().terrain;
    for (int a = 0; a < int(sets.size()); ++a)
        for (int b = argc > 5 ? 0 : a + 1; b < int(sets.size()); ++b) {
            if ((only0 >= 0 && a != only0) || (only1 >= 0 && b != only1)) continue;
            int win[2] = {}, draw = 0;
            double sum = 0, near = 0;
            for (int k = 0; k < n; ++k) {
                const int swap = k % 2; // стороны меняем: игрок и противник стартуют в разных условиях
                Sim s(terrain);
                s.startCanyonApproach(-40000 + 1500 * (k / 2 % 9), 5000 + 400 * (k / 2 % 7));
                Loadout l[2];
                Pilot p[2] = {Pilot(0), Pilot(1)};
                for (int i = 0; i < 2; ++i) {
                    const Preset& x = sets[size_t(i ^ swap ? b : a)];
                    l[i] = Loadout::make(x.hull, x.weapons);
                    p[i].setLevel(level[i ^ swap]);
                    p[i].adapt(l[i]);
                }
                Combat c(s, {}, uint32_t(k + 1), l[0], l[1]);
                Input i0, i1;
                Command c0, c1;
                double least = 1e9;
                while (!c.over() && c.t < 600) {
                    p[0].control(c, 1 / 60.0, i0, c0);
                    p[1].control(c, 1 / 60.0, i1, c1);
                    c.step(1 / 60.0, i0, c0, i1, c1);
                    least = std::min(least, length(s.s.r - c.enemy.s.r));
                }
                if (c.winner == 0 || c.winner == 1) ++win[c.winner ^ swap];
                else ++draw;
                sum += c.t;
                near += least / 1000;
            }
            std::printf("%s — %s: %d : %d, без исхода %d; бой %.0f с, сошлись до %.0f км\n", sets[size_t(a)].name, sets[size_t(b)].name, win[0], win[1], draw, sum / n, near / n);
            std::fflush(stdout);
        }
}
