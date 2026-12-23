// Дуэли двух автоматов: длительность и исход при текущих числах. Запуск: duels [сколько] [ключи]
// Ключи: v — подробно; s, d, e — первый пилот не умеет тихий режим, ловушки, уклонение;
// g — первый без рельсотрона, G — оба.
// Третье и четвёртое числа: за сколько секунд до удара боты начинают рывок и ближе скольких км не подходят; пятое — запас скорости ракеты, м/с; шестое и седьмое — ракеты и ловушки второго.
// k — оба делают рывок лишь от 40% ракет, как противник в игре.
// i — первый ничего не делает, h — реагирует с опозданием 1,5 с, как человек, H — второй так же.
#include "../core/combat.h"
#include <cstdio>
#include <cstdlib>
#include <map>
using namespace sim;
int main(int argc, char** argv) {
    const int n = argc > 1 ? std::atoi(argv[1]) : 20;
    const std::string opt = argc > 2 ? argv[2] : "";
    auto has = [&](char ch) { return opt.find(ch) != std::string::npos; };
    const bool verbose = has('v');
    int win[3] = {}, unfinished = 0;
    std::map<std::string, int> all;
    double sum = 0, lo = 1e9, hi = 0, silent = 0, live = 0, total = 0;
    int fate[2][7][3] = {};
    double from[2] = {};
    auto terrain = Sim().terrain;
    for (int k = 0; k < n; ++k) {
        Sim a(terrain);
        a.startCanyonApproach(-40000 + 1500 * (k % 9), 5000 + 400 * (k % 7));
        CombatParams par;
        if (argc > 5) par.missileDv = std::atof(argv[5]);
        if (argc > 6) par.foeMissiles = std::atoi(argv[6]);
        if (argc > 7) par.foeDecoys = std::atoi(argv[7]);
        Combat c(a, par, uint32_t(k + 1));
        Pilot p0(0), p1(1);
        p0.useSilent = !has('s');
        p0.useDecoys = !has('d');
        p0.evade = !has('e');
        if (has('g')) p0.useGun = false;
        if (has('G')) p0.useGun = p1.useGun = false;
        if (has('h')) p0.reaction = 1.5;
        if (has('H')) p1.reaction = 1.5;
        if (has('k')) p0.skill = p1.skill = 0.4;
        if (has('b')) { p0.decoyAt = 18; p0.breakAt = 18; } // бросает ловушки сразу по тревоге и под тягой
        if (argc > 3 && !has('b')) p0.breakAt = p1.breakAt = std::atof(argv[3]);
        if (argc > 4) p0.standoff = p1.standoff = std::atof(argv[4]) * 1000;
        Input i0, i1;
        Command c0, c1;
        while (!c.over() && c.t < 900) {
            p0.control(c, 1 / 60.0, i0, c0);
            p1.control(c, 1 / 60.0, i1, c1);
            if (has('i')) { i0 = {}; c0 = {}; }
            c.step(1 / 60.0, i0, c0, i1, c1);
            total += 2;
            silent += c.f[0].silent + c.f[1].silent;
            live += c.f[0].track.live + c.f[1].track.live;
            for (auto& e : c.events) {
                // Судьба ракет по дальности пуска: пока в воздухе не больше одной ракеты стороны, исход относится к ней.
                if (e.kind == "launch") { from[e.side] = length(a.s.r - c.enemy.s.r); }
                int own = e.kind == "debris" || e.kind == "direct" ? 1 - e.side : e.kind == "miss" || e.kind == "ground" || e.kind == "decoyed" ? e.side : -1;
                if (own >= 0) { int b = std::min(6, int(from[own] / 10000)); ++fate[own][b][e.kind == "debris" || e.kind == "direct" ? 0 : e.kind == "decoyed" ? 1 : 2]; }
                ++all[e.kind];
                if (verbose) std::printf("%6.1f  %d %-9s %.0f  (дист %.1f км, высоты %.1f/%.1f, скорость %.0f/%.0f)\n", e.t, e.side, e.kind.c_str(), e.value,
                                         length(a.s.r - c.enemy.s.r) / 1000, a.clearance() / 1000, c.enemy.clearance() / 1000, length(a.surfVel()), length(c.enemy.surfVel()));
            }
            c.events.clear();
        }
        if (c.over()) ++win[c.winner]; else ++unfinished;
        sum += c.t; lo = std::min(lo, c.t); hi = std::max(hi, c.t);
        if (n <= 10) std::printf("%2d: %4.0f с, исход %d, корпус %.2f/%.2f, КАЗ %d/%d, ракет %d/%d, запас %.1f/%.1f км/с\n", k, c.t, c.winner, c.f[0].hull, c.f[1].hull,
                    c.f[0].kaz, c.f[1].kaz, c.f[0].missiles, c.f[1].missiles, a.deltaV() / 1000, c.enemy.deltaV() / 1000);
    }
    std::printf("итог: первый %d, второй %d, разошлись %d, не закончили %d; длительность %.0f с (%.0f..%.0f); в тишине %.0f%%, противник виден %.0f%%\n",
                win[0], win[1], win[2], unfinished, sum / n, lo, hi, 100 * silent / total, 100 * live / total);
    for (auto& p : all) std::printf("  %s %.1f", p.first.c_str(), double(p.second) / n);
    std::puts(" (в среднем на бой)");
    for (int s = 0; s < 2; ++s)
        for (int b = 0; b < 7; ++b)
            if (int all = fate[s][b][0] + fate[s][b][1] + fate[s][b][2])
                std::printf("  пуски %s с %d-%d км: попали %d, на ловушку %d, мимо %d (%.0f%%)\n", s ? "второго" : "первого", b * 10, b * 10 + 10, fate[s][b][0], fate[s][b][1], fate[s][b][2], 100.0 * fate[s][b][0] / all);
}
