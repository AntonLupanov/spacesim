#pragma once
#include "sim.h"
#include <deque>
#include <random>

namespace sim {
// Бой двух кораблей у Энцелада. Правила одни для всех: игрок и противник видят только то, что дают их сканеры.
// Главный выбор: с двигателем тебя видно, но путь непредсказуем; без двигателя не видно, но путь можно рассчитать.
// Все числа стартовые и правятся в game/config.json, раздел combat.
struct CombatParams {
    // Дальность, с которой пассивный сканер замечает корабль, м.
    double seeEngine = 250000, seeIdle = 90000, seeSilent = 15000, seeRadar = 300000; // последнее — включённый радар противника
    double trackNoise = 20;          // м/с, ошибка скорости цели, с которой её теряют: расчёт пути со временем врёт
    double radarRange = 120000;      // что видит собственный активный радар
    double silentTime = 240;         // с до перегрева в тихом режиме
    double coolTime = 60;            // с на полное остывание
    double coldGasG = 0.25;          // маневровые в тихом режиме
    double coldGasDv = 60;           // м/с, запас холодного газа на бой: бесконечно сползать в тишине нельзя
    int missiles = 8, decoys = 8, kaz = 4;
    int foeMissiles = -1, foeDecoys = -1; // у противника; -1 — столько же, сколько у игрока
    double missileAccelG = 25, missileDv = 2700, missileClosing = 2200; // м/с
    double missileSpread = 0.07;     // разброс запаса ракет: исход манёвра не предрешён
    double missileBlind = 1.8;       // с до удара, когда ракета уже не успевает править курс: короткий рывок в этот миг уводит
    double seekerEngine = 80000, seekerIdle = 30000, seekerSilent = 4000;
    double seeMissileBurn = 150000, seeMissileCoast = 25000;
    double kazRange = 150;           // м, на такой дальности сбивается ракета
    double fuse = 60;                // м, ближе ракета поражает корабль без КАЗ
    double decoyTime = 8;            // с горения ловушки
    double decoyCoast = 0.65, decoyThrust = 0.35; // шанс увести ракету без тяги и с тягой
    double decoyReload = 4;          // с между ловушками: плотный залп не отбить
    double decoyRegain = 0.4;        // шанс, что ракета снова найдёт корабль, когда ловушка догорит раньше времени
    double debris = 0.35;            // урон обломками при сближении 2 км/с, растёт как квадрат скорости
    // Рельсотрон: снаряд не управляется, КАЗ его не берёт. Попадает в того, кто летит без тяги; тяга вбок уводит.
    int slugs = 24;
    double slugSpeed = 8000, slugRange = 30000; // м/с и м
    double slugReload = 3, slugScatter = 0.0006; // с; разброс, радиан
    double slugHit = 12, slugDamage = 0.16;      // м; доля корпуса за попадание
    double engineLoss = 0.5;                     // сколько тяги отнимает полностью разбитый двигатель
    double slugMissileHit = 8;                   // м, ближе снаряд сбивает ракету
    double slugVsMissile = 25000;                // м, с такой дальности рельсотрон берёт ракеты
    double slugHeat = 0.06, slugFlash = 3;       // тепло за выстрел; с, сколько выстрел выдаёт стрелка
    double gunCone = 0.05;                       // радиан, на столько ствол доворачивается сам
    double reload = 4;               // с между пусками
    double escapeRange = 200000;     // м, дальше бой окончен
};
enum System { SYS_SENSOR, SYS_ENGINE, SYS_RADIATOR, SYS_LAUNCHER, SYS_COUNT };

struct Track { // что сторона знает о противнике
    bool known = false, live = false; // live — видим прямо сейчас
    State s;                          // последнее известное, дальше считаем свободный полёт
    double seen = -1e9;               // когда видели
    bool told = false;                // о контакте уже сообщили
    double blind = 0, exposed = 0;    // сколько секунд после потери он был закрыт рельефом и сколько на виду без тяги
    double error = 0;                 // радиус зоны, где он может быть, м
    bool burning = false;
};
struct Command { // разовые команды и переключатели
    bool launch = false, decoy = false, silent = false, radar = false, fire = false;
};
struct Fighter {
    Sim* ship = nullptr;
    Track track;
    bool silent = false, radar = false, overheated = false, alive = true;
    double throttle = 0; // действительная тяга
    double coldGas = 0; // сколько м/с холодного газа осталось
    double heat = 0, reload = 0, hull = 1;
    double damage[SYS_COUNT] = {};
    bool antiMissile = false; // рельсотрон сам выбирает подлетающую ракету вместо корабля
    int missiles = 0, decoys = 0, kaz = 0, slugs = 0;
    double gunReload = 0, flash = 0, decoyWait = 0;
    double signature = 0; // с какой дальности нас сейчас видно, м
};
struct Missile {
    int id = 0, owner = 0;
    State s;
    double dv = 0, age = 0, blind = 0;
    bool burning = false, boost = true;
    int decoy = -1;        // номер ловушки, на которую отвлеклась
    State lure;            // где эта ловушка; если она догорела, а ракета не поняла — где была бы
    bool seen[2] = {};     // видят ли её стороны
    bool guided = false;   // есть ли сейчас цель
    double tgo = 1e9, closing = 0;
};
struct Decoy { int id = 0, owner = 0; State s; double left = 0; };
struct Slug { int owner = 0; State s; double age = 0; };
struct Event { double t; int side; std::string kind; double value; Vec3 pos; };

class Combat {
public:
    Combat(Sim& player, const CombatParams& p, uint32_t seed = 1);
    CombatParams par;
    Sim enemy;
    Fighter f[2];
    std::vector<Missile> missiles;
    std::vector<Decoy> decoys;
    std::vector<Slug> slugs;
    std::vector<Event> events; // читатель очищает сам
    double t = 0;
    int winner = -1;           // 0, 1; 2 — разошлись
    bool over() const { return winner >= 0; }

    // Один общий шаг (не больше 1/30 с). Двигает оба корабля.
    void step(double dt, Input in0, const Command& c0, Input in1, const Command& c1);
    const Missile* gunMissile(int side) const; // ракета, по которой сейчас наводится рельсотрон; nullptr — по кораблю
    Vec3 aim(int side) const;          // куда стрелять из рельсотрона, чтобы попасть в цель без тяги
    bool underFire(int side) const;    // видны ли летящие в нас снаряды
    State predicted(int side) const;   // где, по расчёту стороны, сейчас противник
    bool lineOfSight(const Vec3& a, const Vec3& b) const;
    double maxWarp() const;

private:
    std::mt19937 rng;
    int nextId = 1;
    double senseIn = 0;
    bool los = true;
    double rnd() { return rng() / 4294967296.0; } // не std::uniform_real_distribution: она разная в MSVC и GCC
    void prepare(int side, Input& in, const Command& c, double dt);
    void sense(double dt);
    void moveMissiles(double dt);
    void moveSlugs(double dt);
    void hit(int side, const Missile& m, double speed);
    void say(int side, const char* kind, double v, const Vec3& pos) { events.push_back({t, side, kind, v, pos}); }
};

// Пилот-автомат. Берёт только то, что известно его стороне.
class Pilot {
public:
    explicit Pilot(int side) : side(side) {}
    void control(const Combat& c, double dt, Input& in, Command& cmd);
    double reaction = 0;     // с, с такой задержкой доходят решения: у бота нет человеческого опоздания
    bool useGun = true;
    double gunRange = 22000, gunEvery = 5; // м и с между выстрелами
    double standoff = 14000; // м, до какой дистанции идёт в атаку
    double gentle = 0.2;     // тяга обычного маневрирования: полная за секунды унесла бы с орбиты
    double cruise = 400;     // м/с, быстрее не летает: унесёт от спутника
    double decoyAt = 7;      // с до удара, когда начинает сбрасывать ловушки
    double skill = 1;        // доля ракет, от которых вовремя делает рывок
    double breakAt = 5;      // с до удара, когда начинает рывок поперёк
    double launchEvery = 40; // с между пусками
    const char* mood = "";
    bool useSilent = true, useDecoys = true, evade = true; // для проверки, что приёмы действительно помогают

private:
    struct Order { double t; Input in; Command cmd; };
    std::deque<Order> queue;
    void decide(const Combat& c, double dt, Input& in, Command& cmd);
    int side;
    double sinceLaunch = 30, sinceDecoy = 100, burnLeft = 0, radarLeft = 0, lost = 0, quiet = 0;
    bool calm = false;
    double pulse = 0, side2 = 1;
    double gunIn = 0, jink = 0, fired = 0;
    Vec3 jinkDir;
    int threat = 0; // от какой ракеты уклоняемся: сторону выбираем один раз
    bool brake = false, hide = false;
    Vec3 burnDir;
};
} // namespace sim
