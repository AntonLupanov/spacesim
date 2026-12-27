#pragma once
#include "sim.h"
#include <deque>
#include <random>
#include <vector>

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
    double coldGasDv = 150;          // м/с, запас холодного газа: бесконечно сползать в тишине нельзя
    double coldGasRefill = 3;        // м/с за секунду: вне тихого режима запас пополняется из общего топлива
    int tubeLoad = 2;                // ракет на одну пусковую шахту, вместе с той, что уже в ней
    double tubeReload = 40;          // с, перезарядка шахты
    double tubeSwap = 40;            // с, замена головок наведения: ракеты одинаковые, поэтому годится весь погреб
    double salvoSpread = 250;        // м, на столько ракеты одного залпа расходятся от прямой на цель
    int decoys = 8, kaz = 4;
    int foeDecoys = -1;              // у противника; -1 — столько же, сколько у игрока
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
    // Рельсотрон — дальний бой: быстрый точный снаряд против того, кто летит по инерции. Долго перезаряжается.
    int slugs = 10;                              // на одно орудие
    double slugSpeed = 10000, slugRange = 60000; // м/с и м
    double slugReload = 16, slugScatter = 0.00015; // с; разброс, радиан
    double slugHit = 12, slugDamage = 0.2;        // м; доля корпуса за попадание. Стержень на 10 км/с броня не держит
    double slugMissileHit = 8;                   // м, ближе снаряд сбивает ракету
    double slugHeat = 0.15, slugFlash = 3;       // тепло за выстрел; с, сколько выстрел выдаёт стрелка
    double gunCone = 0.05;                       // радиан, на столько ствол доворачивается сам
    // Лазер — защита вблизи: греет ракету, пока та не взорвётся. На весь залп заряда не хватает.
    double laserRange = 8000, laserKill = 1.1;   // м; с облучения ракеты в упор (во второй половине дальности слабее)
    double laserHull = 0.15;                     // доля корпуса за секунду вплотную
    double laserNear = 2500;                     // м; дальше пятно расплывается, и урон падает как квадрат расстояния
    double laserAlert = 8;                       // с до удара: ближе лазер сам переводится с корабля на ракету
    double laserTime = 5, laserCharge = 25;      // с непрерывной работы; с полной зарядки
    double laserCone = 0.6;                      // радиан, поворотная башня
    double laserHeat = 0.03;                     // тепло стрелка за секунду
    double laserWarm = 0.06;                     // тепло цели за секунду: горячий корабль не спрячется в тишине
    // Тяжёлый лазер: не промахивается, греет корабль, но по ракетам наводится слишком медленно.
    double heavyRange = 25000, heavyHull = 0.04, heavyWarm = 0.15; // м; доля корпуса и тепла цели за секунду
    double heavyNear = 12000;                    // м, до этой дальности пятно не расплывается
    double heavyMissile = 10000;                 // м, то же для ракеты: её обшивка тонкая, хватает и расплывшегося пятна
    double heavyKill = 0.8, heavyLock = 1.5, heavyShot = 0.95; // с облучения ракеты; с наведения на неё; доля заряда одного лазера за сбитую
    double heavyTime = 8, heavyCharge = 20;      // с работы; с полной зарядки
    double heavyCone = 0.05, heavyHeat = 0.05;   // радиан; тепло стрелка за секунду
    // Импульсная пушка: попасть трудно, зато корабль надолго остаётся без управления и активной защиты, и его добивают ракетами.
    int pulses = 10;                             // на одно орудие
    double pulseSpeed = 5000, pulseRange = 25000, pulseReload = 30, pulseScatter = 0.0003;
    double pulseHit = 25, pulseStun = 16;        // м; с
    double pulseDamage = 0.08, pulseHeat = 0.1;
    bool pulseKaz = true;                        // отключает и активную защиту: ракета попадает прямо в корабль
    // Автопушка — ближний бой: много снарядов с разбросом.
    int rounds = 800;                            // на один ствол
    double shellSpeed = 2500, shellRange = 20000, shellRate = 20; // м/с, м, выстрелов в секунду
    double shellScatter = 0.004, shellHit = 10, shellDamage = 0.01; // радиан; м; доля корпуса
    double shellMissileHit = 0.8;                // м
    double shellCone = 0.08, shellHeat = 0.015;  // радиан; тепло за секунду
    double engineLoss = 0.5;                     // сколько тяги отнимает полностью разбитый двигатель
    double escapeRange = 200000;     // м, дальше бой окончен
};
enum Weapon { RAIL, LASER, CANNON, MISSILE, PULSE, HEAVY, ANTIRAD, WEAPONS };
inline bool isMissile(int w) { return w == MISSILE || w == ANTIRAD; }
// Места под оружие. Осевое — отдача идёт через центр масс; курсовое — у носа; шахта — для ракет.
enum Mount { AXIAL, NOSE, TUBE, MOUNTS };
inline int mountOf(int w) { return isMissile(w) ? TUBE : w == LASER || w == CANNON ? NOSE : AXIAL; }
struct Hull { const char* name; int slots[MOUNTS]; double harm; int spare; }; // harm — какая доля урона проходит через броню; рельсотрона это не касается; spare — лишние ракеты на каждую шахту
extern const Hull HULLS[3]; // снайпер, штурмовик, ракетчик
struct Loadout {
    int hull = -1;
    int count[WEAPONS] = {1, 1, 1, 2}; // по умолчанию всего понемногу: такой корабль есть только в тестах
    // Лишнее и несовместимое с местами корпуса отбрасывается.
    static Loadout make(int hull, const std::vector<int>& weapons);
};
struct Preset { const char* name; const char* note; int hull; std::vector<int> weapons; };
const std::vector<Preset>& presets();
enum System { SYS_SENSOR, SYS_ENGINE, SYS_RADIATOR, SYS_LAUNCHER, SYS_COUNT };

struct Track { // что сторона знает о противнике
    bool known = false, live = false; // live — видим прямо сейчас
    State s;                          // последнее известное, дальше считаем свободный полёт
    double seen = -1e9;               // когда видели
    bool told = false;                // о контакте уже сообщили
    double blind = 0, exposed = 0;    // сколько секунд после потери он был закрыт рельефом и сколько на виду без тяги
    double error = 0;                 // радиус зоны, где он может быть, м
    bool burning = false;
    bool byRadar = false;             // видим только благодаря своему радару
};
struct Command { // разовые команды и переключатели
    bool launch = false, decoy = false, silent = false, radar = false, fire = false;
    int weapon = RAIL;       // чем стрелять по fire; по launch — вид ракет, всё остальное значит обычные
    int load = -1;           // каким видом ракет зарядить все шахты; -1 — не менять
    int salvo = 1;           // ракет в пуске; 0 — из всех заряженных шахт
    bool atMissile = false;  // рельсотрон и автопушка целятся в ближайшую ракету, а не в корабль
};
struct Tube { int type = MISSILE; bool full = true; double wait = 0; }; // full — ракета в шахте или заряжается; остальные лежат в общем погребе
struct Fighter {
    Sim* ship = nullptr;
    Loadout load;
    std::vector<Tube> tubes;
    int stock[WEAPONS] = {}; // ракеты в погребе, по видам
    double stun = 0; // с, сколько ещё не работает управление
    Track track;
    bool silent = false, radar = false, overheated = false, alive = true;
    double throttle = 0; // действительная тяга
    bool painted = false; // нас облучает радар противника
    bool strafe = false; // работают маневровые: путь не рассчитать
    double coldGas = 0; // сколько м/с холодного газа осталось
    double heat = 0, hull = 1;
    double damage[SYS_COUNT] = {};
    int decoys = 0, kaz = 0, slugs = 0, rounds = 0, pulses = 0;
    double railWait[2] = {}, pulseWait[2] = {}; // перезарядка каждого осевого орудия
    double gap = 0, flash = 0, decoyWait = 0;   // gap — пауза между выстрелами сдвоенного орудия
    double shellWait = 0, burst = -10; // с до следующего снаряда автопушки; когда стреляла в последний раз
    double charge = 1, heavyCharge = 1;           // заряд лазеров
    bool drained = false, heavyDrained = false;   // разряжен полностью: ждём, пока накопится
    bool beam = false;                 // луч включён
    double lock = 0;                   // с, сколько тяжёлый лазер уже держит ракету
    int lockOn = 0;                    // какую
    Vec3 beamTo;                       // где он кончается

    int missiles(int type) const { int n = stock[type]; for (auto& x : tubes) n += x.full && x.type == type; return n; }
    int tubesOf(int type) const { int n = 0; for (auto& x : tubes) n += x.full && x.type == type; return n; }
    int loaded(int type) const { int n = 0; for (auto& x : tubes) n += x.type == type && x.full && x.wait <= 0; return n; }
    double tubeWait(int type) const { double w = 1e9; for (auto& x : tubes) if (x.type == type && x.full) w = std::min(w, x.wait); return w > 1e8 ? 0 : w; }
    double harm() const { return load.hull < 0 ? 1 : HULLS[load.hull].harm; }
    double gunWait(int w) const; // до готовности ближайшего осевого орудия
    int ammo(int w) const;       // 1 у лазеров: патроны им не нужны
    bool has(int w) const { return load.count[w] > 0 && ammo(w) > 0; }

    double signature = 0; // с какой дальности нас сейчас видно, м
};
struct Missile {
    int id = 0, owner = 0;
    bool antirad = false;  // идёт только на включённый радар, ловушек не замечает
    Vec3 apart;            // куда отходит от остальных ракет залпа
    State s;
    double dv = 0, age = 0, blind = 0, heat = 0; // heat: 1 — лазер взорвал
    bool burning = false, boost = true;
    int decoy = -1;        // номер ловушки, на которую отвлеклась
    State lure;            // где эта ловушка; если она догорела, а ракета не поняла — где была бы. У противорадарной — где радар видели последний раз
    bool seen[2] = {};     // видят ли её стороны
    bool guided = false;   // есть ли сейчас цель
    double tgo = 1e9, closing = 0;
};
struct Decoy { int id = 0, owner = 0; State s; double left = 0; };
struct Slug { int owner = 0; State s; double age = 0; int weapon = RAIL; };
struct Event { double t; int side; std::string kind; double value; Vec3 pos; };

class Combat {
public:
    Combat(Sim& player, const CombatParams& p, uint32_t seed = 1, const Loadout& mine = {}, const Loadout& his = {});
    CombatParams par;
    Sim enemy;
    Fighter f[2];
    void reload(int side, int type); // сменить вид ракет во всех шахтах
    std::vector<Missile> missiles;
    std::vector<Decoy> decoys;
    std::vector<Slug> slugs;
    std::vector<Event> events; // читатель очищает сам
    double t = 0;
    int winner = -1;           // 0, 1; 2 — разошлись
    bool over() const { return winner >= 0; }

    // Один общий шаг (не больше 1/30 с). Двигает оба корабля.
    void step(double dt, Input in0, const Command& c0, Input in1, const Command& c1);
    const Missile* incoming(int side) const;
    const Missile* shotAt(int side, int weapon, bool atMissile) const; // ракета, в которую целится оружие; нет — целится в корабль
    double spot(int weapon, double dist, bool missile = false) const; // какая доля урона лазера доходит до корабля // ближайшая видимая ракета, которая идёт в нас
    Vec3 aim(int side, int weapon = RAIL, bool atMissile = false) const; // куда стрелять, чтобы попасть в цель без тяги
    bool inCone(int side, int weapon, bool atMissile = false) const;     // доведёт ли ствол сам и достанет ли
    bool underFire(int side) const;    // видны ли летящие в нас снаряды
    double range(int weapon) const;
    double shotSpeed(int weapon) const;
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
    void shoot(int side, const Command& c, double dt);
    void launch(int side, const Command& c);
    void warm(int side, double heat);
    void moveSlugs(double dt);
    void hit(int side, const Missile& m, double speed);
    void say(int side, const char* kind, double v, const Vec3& pos) { events.push_back({t, side, kind, v, pos}); }
};

// Пилот-автомат. Берёт только то, что известно его стороне.
class Pilot {
public:
    explicit Pilot(int side) : side(side) {}
    void control(const Combat& c, double dt, Input& in, Command& cmd);
    void setLevel(int level);     // 0 — новичок, 1 — опытный, 2 — ас; вызывать до adapt
    void adapt(const Loadout& l); // выбирает стиль боя под оружие
    void sneak(const Loadout& l); // тактика «тихий подход», после adapt
    double reaction = 0;     // с, с такой задержкой доходят решения: у бота нет человеческого опоздания
    bool useGun = true;
    double gunRange = 35000, gunEvery = 12; // рельсотрон: м и с между выстрелами
    double cannonRange = 7000;             // м, ближе бьёт автопушкой
    double laserUse = 0.3;                 // доля остальных ракет, которые встречает лазером
    double weave = 0.6;                    // какую долю времени на виду смещается маневровыми, чтобы не поймать снаряд
    int salvo = 1;                         // ракет в одном пуске; 0 — из всех шахт
    double standoff = 6000; // м, до какой дистанции идёт в атаку
    double gentle = 0.2;     // тяга обычного маневрирования: полная за секунды унесла бы с орбиты
    bool chase = false;      // целенаправленно сближается и гасит скорость у цели, а не кружит
    double rush = 0;         // м/с, предел скорости сближения при рывке к цели; 0 — подходит короткими рывками
    double rushTo = 3500;    // м, где рывок кончается и начинается стрельба
    double keep = 0;         // м, ближе отходит от корабля с автопушками, который идёт на сближение. 0 — не отходит
    double hold = 0;         // м, выгодная дистанция: издалека подходит к ней, ближе — отходит. 0 — не держит
    double chargeTo = 0;     // м: по нам бьют ракетами издалека — идём рывком до этой дистанции вместо hold. 0 — не идём
    bool chargeFirst = false; // к ракетчику идёт рывком сразу, не дожидаясь обстрела
    double holdSpeed = 600;  // м/с, предел скорости, с которой меняет дистанцию
    double flee = 600, fleeAt = 150, rushed = 300; // м/с: предел скорости у поверхности (унесёт от спутника) и скорость расхождения, которой хватает; с какой скорости сближения отходит
    double burnTime = 9, pause = 0; // с: рывок в атаке и добавка к тишине после него
    double cruise = 400;     // м/с, быстрее не летает: унесёт от спутника
    double decoyAt = 7;      // с до удара, когда начинает сбрасывать ловушки
    double skill = 1;        // доля ракет, от которых вовремя делает рывок
    double salvoSkill = 0.8; // то же для залпа, который лазером не отбить
    double breakAway = 0.4;  // насколько рывок направлен ещё и прочь от ракеты
    double breakAt = 5;      // с до удара, когда начинает рывок поперёк
    bool ace = false;
    bool single = false;     // штурмовиком пускает ракеты вдогонку по одной: от каждой цель уклоняется отдельно и теряет ход
    bool usePulse = false;   // импульсную пушку готовит так же, как рельсотрон: выстрел важнее манёвра
    double combo = 0;        // с: глушит, только если рельсотрон зарядится за это время, чтобы сразу добить; 0 — глушит всегда
    bool swapRockets = false; // меняет ракеты в шахтах: против того, кто не включает радар, противорадарные бесполезны
    int scare = 1;           // от корабля со столькими автопушками отходит
    double gunRadar = 0;     // с: цель пропала, а рельсотрон заряжен — через столько подсвечивает её радаром и стреляет; 0 — не подсвечивает
    bool wary = false;       // к кораблю с несколькими автопушками не подкрадывается
    double glide = 0;        // м/с: набрав скорость с такой точностью, дальше идёт к цели в тишине; 0 — на тяге до конца
    double heavyAt = 20000;  // м, с какой дистанции бьёт тяжёлым лазером: дальше пятно расплывается и заряд тратится зря
    bool burnFirst = false;  // заряженный тяжёлый лазер важнее манёвра
    bool finish = false;     // по оглушённому сразу пускает все заряженные ракеты
    bool saveRockets = false; // не тратит ракеты до оглушения
    double pulseAt = 17500;  // м, с какой дистанции стреляет из импульсной пушки
    double fleeRange = 12000; // м, с какой дистанции пускает ракеты, пока отходит
    double fleePress = 20000; // м, то же, пока отходит от штурмовика
    double returnFire = 0;   // с до удара ракеты: пока осталось больше, стреляет из рельсотрона, а не готовит уклонение; 0 — не отстреливается
    double cannonFire = 0;   // то же для автопушки вблизи
    bool launchUnder = false; // пускает ракеты и во время уклонения: нос для этого не нужен
    bool stand = false;      // под обстрелом тоже сначала стреляет, если орудие готово
    double launchEvery = 40; // с между пусками
    double launchRange = 60000; // м, дальше ракеты не пускает
    bool radarShot = false;  // включает радар, пока летят свои ракеты
    const char* mood = "";
    bool steady = false;     // задержка только у решений, а прицел держит сразу
    double jinkPause = 2;    // с, перерыв между рывками под обстрелом: в нём корабль уязвим
    double pressRange = 0;   // м, ближе стреляет из рельсотрона и по цели с тягой: заставляет её уклоняться
    double searchAfter = 45, searchEvery = 40; // с: через сколько после потери цели ищет её радаром и как часто
    bool mixed = false;      // пускает обычные и противорадарные ракеты вместе
    bool useSilent = true, useDecoys = true, evade = true; // для проверки, что приёмы действительно помогают

private:
    struct Order { double t; Input in; Command cmd; int engage; bool atMissile; };
    std::deque<Order> queue;
    void decide(const Combat& c, double dt, Input& in, Command& cmd);
    bool engageMissile = false;
    int side, engage = -1, lastRocket = -1; // engage — из чего сейчас целится по кораблю или ракете
    double sinceLaunch = 30, sinceDecoy = 100, burnLeft = 0, radarLeft = 0, lost = 0, quiet = 0;
    bool calm = false, beaming = false;
    double pulse = 0, side2 = 1;
    double gunIn = 0, jink = 0, fired = 0;
    Vec3 jinkDir;
    bool charging = false; // противник бьёт ракетами издалека, больше не ждём
    double pressed = 0; // с, сколько ещё считаем, что на нас идут вплотную
    double luck = 0;     // 0..1, удастся ли уклонение от этого залпа: сравнивается с навыком
    Vec3 dodge;          // сторона уклонения, одна на весь залп
    double calmAt = -1e9; // когда последний раз уклонялись
    bool gliding = false, shifting = false; // shifting — меняет дистанцию, а не держит
    double paintedAt = -1e9;
    bool brake = false, hide = false;
    Vec3 burnDir;
};
} // namespace sim
