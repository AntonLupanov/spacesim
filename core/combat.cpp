#include "combat.h"
#include <array>

namespace sim {
const Hull HULLS[3] = {{"Снайпер", {2, 0, 2}, 1, 0}, {"Штурмовик", {0, 4, 2}, 0.6, 0}, {"Ракетчик", {0, 1, 4}, 1, 2}};

const std::vector<Preset>& presets() {
    static const std::vector<Preset> all = {
        {"Снайпер", "Два рельсотрона: держитесь далеко и ловите цель без тяги", 0, {RAIL, RAIL, MISSILE, MISSILE}},
        {"Глушитель", "Импульсная пушка отключает управление, рельсотрон добивает", 0, {PULSE, RAIL, MISSILE, MISSILE}},
        {"Прожигатель", "Тяжёлые лазеры не промахиваются и не дают спрятаться", 0, {HEAVY, HEAVY, MISSILE, ANTIRAD}},
        {"Штурмовик", "Сбивайте ракеты лазером, подходите вплотную, бейте автопушками", 1, {CANNON, CANNON, CANNON, LASER, MISSILE, MISSILE}},
        {"Ракетчик", "Залп из четырёх ракет лазером не отбить", 2, {LASER, MISSILE, MISSILE, MISSILE, MISSILE}},
    };
    return all;
}

Loadout Loadout::make(int hull, const std::vector<int>& weapons) {
    Loadout l;
    l.hull = std::clamp(hull, 0, 2);
    for (int& n : l.count) n = 0;
    int used[MOUNTS] = {};
    for (int w : weapons)
        if (w >= 0 && w < WEAPONS && used[mountOf(w)] < HULLS[l.hull].slots[mountOf(w)]) {
            ++used[mountOf(w)];
            ++l.count[w];
        }
    return l;
}

double Fighter::gunWait(int w) const {
    const double* x = w == PULSE ? pulseWait : railWait;
    double best = 1e9;
    for (int i = 0; i < std::min(2, load.count[w]); ++i) best = std::min(best, x[i]);
    return std::max(best, gap);
}
int Fighter::ammo(int w) const {
    return w == RAIL ? slugs : w == PULSE ? pulses : w == CANNON ? rounds : isMissile(w) ? missiles(w) : 1;
}

double Combat::range(int w) const {
    return w == RAIL ? par.slugRange : w == PULSE ? par.pulseRange : w == LASER ? par.laserRange : w == HEAVY ? par.heavyRange : w == CANNON ? par.shellRange : 1e9;
}
double Combat::shotSpeed(int w) const { return w == CANNON ? par.shellSpeed : w == PULSE ? par.pulseSpeed : par.slugSpeed; }

Combat::Combat(Sim& player, const CombatParams& p, uint32_t seed, const Loadout& mine, const Loadout& his) : par(p), enemy(player.terrain), rng(seed) {
    enemy.t = player.t;
    enemy.ship = player.ship;
    enemy.startCanyonApproach(25000, 4000);
    // Противник идёт навстречу, вдоль ущелья к его началу.
    enemy.s.v = -enemy.s.v;
    enemy.q = Quat::lookAlong(enemy.s.v, enemy.s.r);
    f[0].ship = &player;
    f[1].ship = &enemy;
    for (int i = 0; i < 2; ++i) {
        const Loadout& l = f[i].load = i ? his : mine;
        for (int w : {MISSILE, ANTIRAD})
            for (int n = 0; n < l.count[w]; ++n) {
                f[i].tubes.push_back({w, true, 0});
                f[i].stock[w] += p.tubeLoad + (l.hull < 0 ? 0 : HULLS[l.hull].spare) - 1;
            }
        f[i].decoys = i && p.foeDecoys >= 0 ? p.foeDecoys : p.decoys;
        f[i].kaz = p.kaz;
        f[i].coldGas = p.coldGasDv;
        f[i].slugs = p.slugs * l.count[RAIL];
        f[i].pulses = p.pulses * l.count[PULSE];
        f[i].rounds = p.rounds * l.count[CANNON];
        f[i].signature = p.seeIdle;
    }
    // Стороны примерно знают, где искать друг друга.
    for (int i = 0; i < 2; ++i) {
        Track& k = f[i].track;
        k.known = true;
        k.s = f[1 - i].ship->s;
        k.seen = 0;
        k.blind = 25;
    }
}

bool Combat::lineOfSight(const Vec3& a, const Vec3& b) const {
    const Body& e = enemy.bodies[ENCELADUS];
    const Vec3 d = b - a;
    const double len = length(d);
    if (len < 1) return true;
    const double k = clampd(-dot(a, d) / (len * len), 0, 1);
    const double low = length(a + d * k) - e.radius;
    if (low > 2700) return true;  // выше любых гор
    if (low < -1900) return false; // ниже дна ущелья
    constexpr int N = 48;
    Vec3 dir[N];
    double h[N], alt[N];
    for (int i = 0; i < N; ++i) {
        const Vec3 p = a + d * ((i + 1.0) / (N + 1));
        alt[i] = length(p) - e.radius;
        dir[i] = normalize(e.toFixed(p, enemy.t));
    }
    enemy.terrain->heights(dir, h, N, 150);
    for (int i = 0; i < N; ++i) if (alt[i] < h[i]) return false;
    return true;
}

State Combat::predicted(int side) const {
    const Track& k = f[side].track;
    if (k.live) return f[1 - side].ship->s;
    return propagate(enemy.bodies[ENCELADUS].mu, k.s, t - k.seen);
}

const Missile* Combat::incoming(int side) const {
    const Missile* best = nullptr;
    for (auto& m : missiles)
        if (m.owner != side && m.seen[side] && m.decoy < 0 && m.closing > 50 && (!best || m.tgo < best->tgo)) best = &m;
    return best;
}

const Missile* Combat::shotAt(int side, int weapon, bool atMissile) const {
    if (isMissile(weapon)) return nullptr;
    const Missile* m = incoming(side);
    // Лёгкий лазер защищает корабль сам, но дальнюю ракету не ждёт: пока она летит, можно бить по кораблю.
    return m && (atMissile || (weapon == LASER && m->tgo < par.laserAlert)) ? m : nullptr;
}

double Combat::spot(int weapon, double dist, bool missile) const {
    const double k = (weapon != HEAVY ? par.laserNear : missile ? par.heavyMissile : par.heavyNear) / std::max(dist, 1.0);
    return dist > range(weapon) ? 0 : std::min(1.0, k * k);
}

Vec3 Combat::aim(int side, int weapon, bool atMissile) const {
    const Missile* inc = shotAt(side, weapon, atMissile);
    const State e = inc ? inc->s : predicted(side), &m = f[side].ship->s;
    const Vec3 r = e.r - m.r, v = e.v - m.v; // притяжение на обоих почти одинаково, поэтому счёт относительный
    if (weapon == LASER || weapon == HEAVY || isMissile(weapon)) return normalize(r);
    const double speed = shotSpeed(weapon);
    double tof = length(r) / speed;
    for (int i = 0; i < 4; ++i) tof = length(r + v * tof) / speed;
    return normalize(r + v * tof);
}

bool Combat::inCone(int side, int weapon, bool atMissile) const {
    const Missile* inc = shotAt(side, weapon, atMissile);
    const double cone = weapon == LASER ? par.laserCone : weapon == CANNON ? par.shellCone : weapon == HEAVY ? par.heavyCone : par.gunCone;
    if (length((inc ? inc->s.r : predicted(side).r) - f[side].ship->s.r) > range(weapon)) return false;
    return dot(aim(side, weapon, atMissile), f[side].ship->forward()) > std::cos(cone);
}

bool Combat::underFire(int side) const {
    for (auto& g : slugs) if (g.owner != side && (g.weapon != CANNON || length(g.s.r - f[side].ship->s.r) < 6000) && lineOfSight(g.s.r, f[side].ship->s.r)) return true;
    return false;
}

double Combat::maxWarp() const {
    if (over()) return 100000;
    if (!slugs.empty()) return 1;
    for (auto& m : missiles) if (m.seen[0]) return 1;
    return f[0].track.live ? 2 : 4;
}

void Combat::prepare(int side, Input& in, const Command& c0, double dt) {
    Fighter& a = f[side];
    Command c = c0;
    a.stun = std::max(0.0, a.stun - dt);
    if (a.stun > 0) { // управление отключено: корабль летит и вращается, как летел
        in = {};
        in.damp = false;
        c = {};
    }
    for (Tube& x : a.tubes) x.wait = std::max(0.0, x.wait - dt);
    for (double& x : a.railWait) x = std::max(0.0, x - dt);
    for (double& x : a.pulseWait) x = std::max(0.0, x - dt);
    a.gap = std::max(0.0, a.gap - dt);
    a.flash = std::max(0.0, a.flash - dt);
    a.radar = c.radar && a.alive;
    if (a.overheated && a.heat < 0.3) a.overheated = false;
    // Тяга и радар несовместимы с тишиной: просьба о тяге сама выводит из тихого режима.
    a.silent = c.silent && !a.overheated && in.throttle <= 0 && !a.radar;
    if (a.silent) {
        a.heat += dt / par.silentTime * (1 + 2 * a.damage[SYS_RADIATOR]);
        if (a.heat >= 1) {
            a.heat = 1;
            a.overheated = true;
            a.silent = false;
            say(side, "overheat", 0, a.ship->s.r);
        }
        in.rcs = a.coldGas > 0 ? in.rcs * std::min(1.0, par.coldGasG / a.ship->ship.rcsAccelG) : Vec3{};
        a.coldGas -= length(in.rcs) * a.ship->ship.rcsAccelG * G0 * dt;
    } else {
        const double fill = std::min(par.coldGasRefill * dt, par.coldGasDv - a.coldGas);
        if (fill > 0 && a.ship->propellant > 0) {
            a.coldGas += fill;
            a.ship->propellant = std::max(0.0, a.ship->propellant - a.ship->mass() * fill / a.ship->ship.exhaust);
        }
        a.heat = std::max(0.0, a.heat - dt / par.coolTime * (1 - 0.7 * a.damage[SYS_RADIATOR]));
    }
    in.throttle *= 1 - par.engineLoss * a.damage[SYS_ENGINE];
    a.throttle = a.ship->propellant > 0 ? in.throttle : 0;
    a.strafe = length(in.rcs) > 0.05;
    double see = a.silent ? par.seeSilent : par.seeIdle * (1 + a.heat); // сброс тепла заметнее
    if (a.strafe && !a.silent) see = std::max(see, par.seeIdle * 1.2);
    if (a.throttle > 0) see = std::max(see, par.seeEngine * (0.5 + 0.5 * a.throttle));
    if (a.radar) see = std::max(see, par.seeRadar);
    if (a.flash > 0) see = std::max(see, par.seeEngine); // вспышку выстрела видно издалека
    a.signature = see;

    a.decoyWait = std::max(0.0, a.decoyWait - dt);
    if (c.decoy && a.decoys > 0 && a.alive && a.decoyWait <= 0) {
        --a.decoys;
        a.decoyWait = par.decoyReload;
        Decoy d;
        d.id = nextId++;
        d.owner = side;
        d.s = a.ship->s;
        const Vec3 r = normalize(Vec3{rnd() - 0.5, rnd() - 0.5, rnd() - 0.5});
        d.s.v += r * 25;
        d.left = par.decoyTime;
        decoys.push_back(d);
        say(side, "decoy", a.decoys, d.s.r);
        const double chance = a.throttle > 0.05 ? par.decoyThrust : par.decoyCoast; // ловушка не ускоряется: цель с тягой от неё отличить легко
        // Одна ловушка — одна ракета, ближайшая. Поэтому залп прорывает защиту.
        Missile* near = nullptr;
        for (Missile& m : missiles)
            if (m.owner != side && m.decoy < 0 && !m.antirad && length(m.s.r - d.s.r) < par.seekerEngine &&
                (!near || length(m.s.r - d.s.r) < length(near->s.r - d.s.r))) near = &m;
        if (near) {
            const bool fooled = rnd() < chance;
            if (fooled) {
                near->decoy = d.id;
                near->lure = d.s;
            }
            say(side, fooled ? "fooled" : "resisted", a.throttle > 0.05, d.s.r);
        }
    }
    shoot(side, c, dt);
    if (isMissile(c.load) && a.alive && a.damage[SYS_LAUNCHER] < 0.8) reload(side, c.load);
    if (c.launch && a.alive && a.damage[SYS_LAUNCHER] < 0.8 && a.track.known) launch(side, c);
}

// Обычная и противорадарная ракеты отличаются только головкой. Меняем её у всех сразу, но шахты это время не стреляют.
void Combat::reload(int side, int type) {
    Fighter& a = f[side];
    const int other = type == ANTIRAD ? MISSILE : ANTIRAD;
    a.stock[type] += a.stock[other];
    a.stock[other] = 0;
    int n = 0;
    for (Tube& x : a.tubes) {
        if (x.full && x.type == type) continue;
        if (!x.full) {
            if (a.stock[type] <= 0) continue;
            --a.stock[type];
        }
        x = {type, true, par.tubeSwap};
        ++n;
    }
    if (n) say(side, "reload", n, a.ship->s.r);
}

// Залп: из каждой заряженной шахты по одной ракете, в полёте они расходятся в стороны.
void Combat::launch(int side, const Command& c) {
    Fighter& a = f[side];
    const int type = c.weapon == ANTIRAD ? ANTIRAD : MISSILE;
    const int n = c.salvo > 0 ? std::min(c.salvo, a.loaded(type)) : a.loaded(type);
    if (n <= 0) return;
    const State foe = predicted(side);
    const Vec3 los1 = normalize(foe.r - a.ship->s.r), x = normalize(cross(los1, normalize(a.ship->s.r))), y = cross(los1, x);
    const double turn = 6.2831853 * rnd();
    int k = 0;
    for (Tube& tube : a.tubes) {
        if (k >= n) break;
        if (tube.type != type || !tube.full || tube.wait > 0) continue;
        tube.full = a.stock[type] > 0;
        a.stock[type] -= tube.full;
        tube.wait = par.tubeReload;
        Missile m;
        m.id = nextId++;
        m.owner = side;
        m.antirad = type == ANTIRAD;
        const double w = turn + 6.2831853 * k++ / n;
        if (n > 1) m.apart = x * std::cos(w) + y * std::sin(w);
        m.s = a.ship->s;
        m.s.v += a.ship->q.rotate({0, -1, 0}) * 20 + m.apart * 20;
        m.lure = foe;
        m.blind = par.missileBlind * (0.7 + 0.6 * rnd());
        m.dv = par.missileDv * (1 + par.missileSpread * (2 * rnd() - 1));
        m.seen[side] = true;
        missiles.push_back(m);
        say(side, m.antirad ? "launch_ar" : "launch", a.missiles(type), m.s.r);
    }
}

// Луч лазера греет корабль. Перегретый не может прятаться в тишине, пока не остынет.
void Combat::warm(int side, double heat) {
    Fighter& a = f[side];
    a.heat = std::min(1.0, a.heat + heat);
    if (a.heat >= 1 && !a.overheated) {
        a.overheated = true;
        a.silent = false;
        say(side, "overheat", 1, a.ship->s.r);
    }
}

void Combat::shoot(int side, const Command& c, double dt) {
    Fighter& a = f[side];
    a.shellWait = std::max(-dt, a.shellWait - dt);
    a.beam = false;
    const bool able = c.fire && a.alive && a.damage[SYS_LAUNCHER] < 0.8 && a.has(c.weapon);
    const Vec3 nose = a.ship->forward();
    auto spawn = [&](const Vec3& at, double scatter) {
        const Vec3 x = normalize(cross(at, std::fabs(dot(at, normalize(a.ship->s.r))) < 0.99 ? a.ship->s.r : Vec3{1, 2, 3})), y = cross(at, x);
        const double q = scatter * std::sqrt(rnd()), w = 6.2831853 * rnd();
        Slug g;
        g.owner = side;
        g.weapon = c.weapon;
        g.s = a.ship->s;
        g.s.v += normalize(at + (x * std::cos(w) + y * std::sin(w)) * q) * shotSpeed(c.weapon);
        slugs.push_back(g);
    };
    if (able && (c.weapon == RAIL || c.weapon == PULSE) && a.gunWait(c.weapon) <= 0 && a.track.known && inCone(side, c.weapon, c.atMissile)) {
        const bool rail = c.weapon == RAIL;
        double* wait = rail ? a.railWait : a.pulseWait;
        *std::min_element(wait, wait + std::min(2, a.load.count[c.weapon])) = rail ? par.slugReload : par.pulseReload;
        a.gap = 0.6;
        const int left = --(rail ? a.slugs : a.pulses);
        a.flash = par.slugFlash;
        a.heat = std::min(1.0, a.heat + (rail ? par.slugHeat : par.pulseHeat));
        spawn(aim(side, c.weapon, c.atMissile), rail ? par.slugScatter : par.pulseScatter);
        say(side, rail ? "gun" : "pulse_gun", left, a.ship->s.r);
    }
    if (able && c.weapon == CANNON) {
        // Цель в секторе — ствол доводится сам, иначе очередь идёт по носу.
        const Vec3 at = a.track.known && inCone(side, CANNON, c.atMissile) ? aim(side, CANNON, c.atMissile) : nose;
        if (t - a.burst > 1) say(side, "burst", a.rounds, a.ship->s.r);
        a.burst = t;
        a.flash = std::max(a.flash, 0.5);
        a.heat = std::min(1.0, a.heat + par.shellHeat * dt);
        while (a.shellWait <= 0 && a.rounds > 0) {
            --a.rounds;
            a.shellWait += 1 / (par.shellRate * a.load.count[CANNON]);
            spawn(at, par.shellScatter);
        }
    }
    // Лазеры. Накопилась четверть заряда — можно стрелять снова.
    if (a.charge > 0.25) a.drained = false;
    if (a.heavyCharge >= 1) a.heavyDrained = false; // тяжёлому нужен полный заряд
    // Тяжёлый лазер громоздкий: прежде чем жечь ракету, должен какое-то время вести её носом.
    const Missile* inc = shotAt(side, c.weapon, c.atMissile);
    const bool holds = inc && c.weapon == HEAVY && a.has(HEAVY) && inCone(side, HEAVY, true) && lineOfSight(a.ship->s.r, inc->s.r);
    a.lock = holds ? (a.lockOn == inc->id ? a.lock : 0) + dt : 0;
    a.lockOn = holds ? inc->id : 0;
    const bool light = able && c.weapon == LASER && !a.drained, heavy = able && c.weapon == HEAVY && !a.heavyDrained && (!inc || a.lock > par.heavyLock);
    if (!light) a.charge = std::min(1.0, a.charge + dt / par.laserCharge);
    if (!heavy) a.heavyCharge = std::min(1.0, a.heavyCharge + dt / par.heavyCharge);
    if (!light && !heavy) return;
    a.beam = true;
    const int n = a.load.count[c.weapon];
    const double reach = range(c.weapon);
    const Vec3 own = a.ship->s.r;
    a.beamTo = own + nose * reach;
    auto power = [&](const Vec3& r) { return clampd(2 * (1 - length(r - own) / reach), 0, 1); };
    double drain = 1;
    if (inc && inCone(side, c.weapon, c.atMissile)) {
        // Наведение ведёт одну ракету, поэтому лишние лазеры не ускоряют её подрыв, а продлевают работу.
        drain = 1.0 / n;
        Missile& m = missiles[size_t(inc - missiles.data())];
        a.beamTo = m.s.r;
        if (lineOfSight(own, m.s.r)) m.heat += dt / (heavy ? par.heavyKill : par.laserKill) * (heavy ? spot(HEAVY, length(m.s.r - own), true) : power(m.s.r));
        if (m.heat >= 1) {
            say(side, "shotdown", c.weapon, m.s.r);
            if (heavy) a.heavyCharge -= par.heavyShot / n;
            missiles.erase(missiles.begin() + (inc - missiles.data()));
        }
    } else if (!inc && a.track.live && inCone(side, c.weapon)) {
        Fighter& b = f[1 - side];
        a.beamTo = b.ship->s.r;
        b.hull -= (heavy ? par.heavyHull : par.laserHull) * dt * n * spot(c.weapon, length(b.ship->s.r - own)) * b.harm();
        warm(1 - side, (heavy ? par.heavyWarm : par.laserWarm) * dt * n * power(b.ship->s.r)); // тепло то же, как бы ни расплылось пятно
        if (b.alive && b.hull <= 0) {
            b.alive = false;
            say(1 - side, "destroyed", 0, b.ship->s.r);
        }
    }
    a.heat = std::min(1.0, a.heat + (heavy ? par.heavyHeat : par.laserHeat) * dt);
    double& charge = heavy ? a.heavyCharge : a.charge;
    charge -= dt / (heavy ? par.heavyTime : par.laserTime) * drain;
    if (charge <= (heavy ? 0.05 : 0)) {
        charge = 0;
        (heavy ? a.heavyDrained : a.drained) = true;
    }
}

void Combat::sense(double dt) {
    los = lineOfSight(f[0].ship->s.r, f[1].ship->s.r);
    const double dist = length(f[0].ship->s.r - f[1].ship->s.r);
    for (int i = 0; i < 2; ++i) {
        Fighter &a = f[i], &b = f[1 - i];
        Track& k = a.track;
        const double q = 1 - 0.8 * a.damage[SYS_SENSOR];
        const bool see = los && a.alive && (dist < b.signature * q || (a.radar && dist < par.radarRange * q));
        const bool painted = los && b.radar && b.alive && dist < par.radarRange;
        if (painted && !a.painted) say(i, "painted", dist, a.ship->s.r);
        a.painted = painted;
        k.byRadar = see && dist >= b.signature * q;
        if (see) {
            if (!k.told) say(i, "contact", dist, b.ship->s.r);
            k.told = true;
            k.known = k.live = true;
            k.s = b.ship->s;
            k.seen = t;
            k.blind = k.exposed = k.error = 0;
            k.burning = b.throttle > 0 || b.strafe;
        } else {
            if (k.told && t - k.seen > 3) { // короткие пропадания не объявляем
                say(i, "lost", dist, b.ship->s.r);
                k.told = false;
            }
            if (k.live) k.s.v += normalize(Vec3{rnd() - 0.5, rnd() - 0.5, rnd() - 0.5}) * par.trackNoise * rnd();
            k.live = k.burning = false;
            // Если линия видимости открыта, но цели не видно, значит она без тяги: мог сработать только холодный газ.
            // За горизонтом или горой она могла маневрировать как угодно.
            const bool open = los && dist < par.seeEngine * 0.5 * q;
            (open ? k.exposed : k.blind) += dt;
            k.error = par.trackNoise * (t - k.seen) + 0.5 * par.coldGasG * G0 * k.exposed * k.exposed +
                      std::min(0.5 * b.ship->ship.maxAccelG * G0 * k.blind * k.blind, 400 * k.blind); // дольше набирать скорость у спутника незачем: улетит с орбиты
        }
        for (Missile& m : missiles) {
            if (m.owner == i) { m.seen[i] = true; continue; }
            const double d = length(m.s.r - a.ship->s.r);
            m.seen[i] = d < (m.burning ? par.seeMissileBurn : par.seeMissileCoast) * q && lineOfSight(m.s.r, a.ship->s.r);
        }
    }
    for (Missile& m : missiles) { // головка наведения или подсказка носителя
        const Fighter& b = f[1 - m.owner];
        const double range = b.throttle > 0 ? par.seekerEngine : b.silent ? par.seekerSilent : par.seekerIdle;
        if (m.antirad) {
            m.guided = b.radar && lineOfSight(m.s.r, b.ship->s.r);
            continue;
        }
        m.guided = f[m.owner].track.live || (length(m.s.r - b.ship->s.r) < range && lineOfSight(m.s.r, b.ship->s.r));
    }
}

void Combat::hit(int side, const Missile& m, double speed) {
    Fighter& a = f[side];
    if (a.kaz <= 0 || (a.stun > 0 && par.pulseKaz)) { // оглушённому активная защита не помогает
        a.hull = 0;
        a.alive = false;
        say(side, "direct", speed, a.ship->s.r);
        return;
    }
    --a.kaz;
    const double e = a.harm() * par.debris * (speed / 2000) * (speed / 2000);
    a.hull -= e * (0.6 + 0.5 * rnd());
    double w[SYS_COUNT], sum = 0;
    for (double& x : w) { x = rnd() * rnd(); sum += x; }
    for (int i = 0; i < SYS_COUNT; ++i) a.damage[i] = std::min(1.0, a.damage[i] + e * 2 * w[i] / sum);
    say(side, "debris", speed, m.s.r);
    if (a.hull <= 0) {
        a.alive = false;
        say(side, "destroyed", speed, a.ship->s.r);
    }
}

void Combat::moveMissiles(double dt) {
    const double mu = enemy.bodies[ENCELADUS].mu, R = enemy.bodies[ENCELADUS].radius;
    for (Missile& m : missiles) {
        const int foe = 1 - m.owner;
        m.age += dt;
        // Цель: ловушка, сам корабль или место, где он должен быть по расчёту.
        State target = m.guided ? f[foe].ship->s : predicted(m.owner);
        if (m.antirad) { // радар выключили — летит туда, где тот был бы без манёвра
            m.lure = m.guided ? target : propagate(mu, m.lure, dt);
            target = m.lure;
        }
        if (m.decoy >= 0) {
            const Decoy* d = nullptr;
            for (auto& x : decoys) if (x.id == m.decoy) d = &x;
            if (d) m.lure = d->s;
            else m.lure = propagate(mu, m.lure, dt);
            target = m.lure;
        }
        target.r += m.apart * (par.salvoSpread * clampd((length(target.r - m.s.r) - 4000) / 8000, 0, 1));
        const Vec3 r = target.r - m.s.r, v = target.v - m.s.v;
        const double dist = length(r);
        const Vec3 los1 = normalize(r);
        m.closing = -dot(v, los1);
        m.tgo = m.closing > 50 ? dist / m.closing : 1e9;
        Vec3 acc;
        const double maxA = par.missileAccelG * G0;
        if (m.boost) { // разгон до нужной скорости сближения точно на цель
            const Vec3 need = los1 * std::min(par.missileClosing, 300 + std::sqrt(dist) * 12) + v;
            if (length(need) < maxA * dt * 1.5 || m.dv < par.missileDv * 0.25) m.boost = false;
            else acc = normalize(need) * maxA;
        } else if (m.tgo < 1e8 && (m.decoy >= 0 || m.tgo > m.blind)) { // гасим промах, который получится без поправок
            const Vec3 miss = r + v * m.tgo, side = miss - los1 * dot(miss, los1);
            const double want = 3 * length(side) / (m.tgo * m.tgo);
            if (length(side) > 12 && want > 1.5) acc = normalize(side) * std::min(maxA, want);
        }
        const double use = length(acc) * dt;
        if (use > m.dv) acc = {};
        else m.dv -= use;
        m.burning = length(acc) > 0;
        const double rr = length(m.s.r);
        const Vec3 before = m.s.r;
        m.s.v += (acc - m.s.r * (mu / (rr * rr * rr))) * dt;
        m.s.r += m.s.v * dt;

        // Подрыв по настоящему кораблю, даже если ракета шла на ловушку рядом с ним.
        Fighter& b = f[foe];
        const Vec3 p0 = before - (b.ship->s.r - b.ship->s.v * dt), p1 = m.s.r - b.ship->s.r, dp = p1 - p0;
        const double k = clampd(-dot(p0, dp) / std::max(1e-9, dot(dp, dp)), 0, 1), nearest = length(p0 + dp * k);
        bool gone = false;
        if (b.alive && m.age > 1 && nearest < (b.kaz > 0 && m.decoy < 0 ? par.kazRange : par.fuse)) {
            hit(foe, m, length(m.s.v - b.ship->s.v));
            gone = true;
        }
        if (!gone && m.decoy >= 0 && dist < 60 + m.closing * dt) {
            say(m.owner, "decoyed", 0, m.s.r);
            gone = true;
        }
        const double alt = length(m.s.r) - R;
        if (!gone && alt < 2700 && alt < enemy.terrain->height(normalize(enemy.bodies[ENCELADUS].toFixed(m.s.r, t)), 20)) {
            say(m.owner, "ground", 0, m.s.r);
            gone = true;
        }
        const bool passed = !m.boost && m.closing < 0 && m.decoy < 0;
        if (!gone && (passed || m.age > 240)) {
            say(m.owner, "miss", nearest, m.s.r);
            gone = true;
        }
        if (gone) m.id = 0;
    }
    missiles.erase(std::remove_if(missiles.begin(), missiles.end(), [](const Missile& m) { return m.id == 0; }), missiles.end());
}

void Combat::moveSlugs(double dt) {
    const Body& e = enemy.bodies[ENCELADUS];
    for (Slug& g : slugs) {
        const bool shell = g.weapon == CANNON, pulse = g.weapon == PULSE;
        const double rr = length(g.s.r);
        const Vec3 before = g.s.r;
        g.s.v += g.s.r * (-e.mu / (rr * rr * rr) * dt);
        g.s.r += g.s.v * dt;
        g.age += dt;
        Fighter& b = f[1 - g.owner];
        const Vec3 p0 = before - (b.ship->s.r - b.ship->s.v * dt), dp = g.s.r - b.ship->s.r - p0;
        const double k = clampd(-dot(p0, dp) / std::max(1e-9, dot(dp, dp)), 0, 1);
        const double alt = length(g.s.r) - e.radius;
        if (b.alive && length(p0 + dp * k) < (shell ? par.shellHit : pulse ? par.pulseHit : par.slugHit)) {
            const double harm = shell || pulse ? b.harm() : 1; // снаряд рельсотрона прошивает броню
            b.hull -= (shell ? par.shellDamage : pulse ? par.pulseDamage : par.slugDamage) * (0.8 + 0.4 * rnd()) * harm;
            if (pulse) b.stun = par.pulseStun;
            double& d = b.damage[int(rnd() * SYS_COUNT) % SYS_COUNT];
            d = std::min(1.0, d + (shell || pulse ? 0.02 : 0.3) * harm * (0.7 + 0.6 * rnd()));
            say(1 - g.owner, shell ? "shell" : pulse ? "stunned" : "slug", pulse ? par.pulseStun : b.hull, b.ship->s.r);
            if (b.hull <= 0) {
                b.alive = false;
                say(1 - g.owner, "destroyed", 0, b.ship->s.r);
            }
            g.age = 1e9;
        }
        for (Missile& m : missiles) {
            if (m.owner == g.owner || m.id == 0 || g.age > 1e8) continue;
            const Vec3 q0 = before - (m.s.r - m.s.v * dt), dq = g.s.r - m.s.r - q0;
            const double kq = clampd(-dot(q0, dq) / std::max(1e-9, dot(dq, dq)), 0, 1);
            if (length(q0 + dq * kq) < (shell ? par.shellMissileHit : par.slugMissileHit)) {
                say(g.owner, "shotdown", g.weapon, m.s.r);
                m.id = 0;
                g.age = 1e9;
                break;
            }
        }
        const bool look = !shell || int(g.age / dt) % 6 == 0; // снарядов автопушки много: рельеф проверяем реже
        if (look && g.age < 1e8 && alt < 2700 && alt < enemy.terrain->height(normalize(e.toFixed(g.s.r, t)), 50)) g.age = 1e9;
    }
    missiles.erase(std::remove_if(missiles.begin(), missiles.end(), [](const Missile& m) { return m.id == 0; }), missiles.end());
    slugs.erase(std::remove_if(slugs.begin(), slugs.end(), [&](const Slug& g) { return g.age > range(g.weapon) / shotSpeed(g.weapon); }), slugs.end());
}

static bool armed(const Fighter& a) {
    for (int w = 0; w < WEAPONS; ++w) if (a.has(w)) return true;
    return false;
}

void Combat::step(double dt, Input in0, const Command& c0, Input in1, const Command& c1) {
    if (over()) {
        f[0].ship->step(dt, in0);
        t += dt;
        return;
    }
    prepare(0, in0, c0, dt);
    prepare(1, in1, c1, dt);
    f[0].ship->step(dt, in0);
    enemy.step(dt, in1);
    t += dt;
    for (Decoy& d : decoys) {
        d.s = propagate(enemy.bodies[ENCELADUS].mu, d.s, dt);
        d.left -= dt;
    }
    for (const Decoy& d : decoys)
        if (d.left <= 0)
            for (Missile& m : missiles)
                if (m.decoy == d.id && rnd() < par.decoyRegain) m.decoy = -1;
    decoys.erase(std::remove_if(decoys.begin(), decoys.end(), [](const Decoy& d) { return d.left <= 0; }), decoys.end());
    senseIn -= dt;
    if (senseIn <= 0) {
        sense(0.2);
        senseIn += 0.2;
    }
    moveMissiles(dt);
    moveSlugs(dt);
    for (int i = 0; i < 2; ++i)
        if (f[i].alive && f[i].ship->status == Status::Crashed) {
            f[i].alive = false;
            say(i, "crash", f[i].ship->impactSpeed, f[i].ship->s.r);
        }
    if (!f[0].alive || !f[1].alive) winner = f[0].alive ? 0 : 1;
    else if (missiles.empty() && slugs.empty() && !armed(f[0]) && !armed(f[1])) winner = 2; // стрелять больше нечем
    else if (f[0].ship->body != ENCELADUS || enemy.body != ENCELADUS || length(f[0].ship->s.r - enemy.s.r) > par.escapeRange) winner = 2;
}

void Pilot::setLevel(int level) {
    level = std::max(0, std::min(level, 2));
    reaction = std::array<double, 3>{1.5, 0.8, 0.4}[size_t(level)];
    skill = std::array<double, 3>{0.2, 0.85, 0.95}[size_t(level)];
    salvoSkill = std::array<double, 3>{0.2, 0.9, 0.95}[size_t(level)]; // ракеты опасны новичку, остальных только отвлекают и тормозят
    laserUse = std::array<double, 3>{0.3, 0.6, 0.9}[size_t(level)];
    weave = std::array<double, 3>{0.8, 0.88, 0.95}[size_t(level)];
    steady = mixed = level > 0;
    single = ace = level > 1;
    jinkPause = std::array<double, 3>{{2, 1, 0.4}}[size_t(level)];
    pressRange = level > 0 ? 30000 : 0;
    if (level > 0) searchAfter = level > 1 ? 8 : 15, searchEvery = 20;
}

void Pilot::adapt(const Loadout& l) {
    const int far = l.count[RAIL] + l.count[PULSE] + l.count[HEAVY], tubes = l.count[MISSILE] + l.count[ANTIRAD];
    breakAt = 5 + reaction * 0.8; // свою задержку пилот знает и начинает раньше
    if (steady) { // рывок длиннее и строго поперёк, ловушки до него: с тягой ракета их почти не путает с кораблём
        breakAt = 7;
        breakAway = 0.2;
        decoyAt = 9;
    }
    salvo = 0;
    launchEvery = 26;
    cannonRange = l.count[CANNON] ? 6000 : 0;
    launchRange = 28000;
    if (far) { // держится далеко; импульсной пушке и лазеру нужно подойти ближе
        // рельсотрон, один или с импульсной пушкой: воюет как снайпер
        const bool sniper = l.count[RAIL] == far || (steady && l.count[RAIL] && l.count[RAIL] + l.count[PULSE] == far);
        standoff = sniper ? 35000 : 14000;
        gunRange = 55000;
        gunEvery = 0;
        pause = 6;
        if (steady && l.count[PULSE]) { // бережёт ракеты до оглушения и глушит, когда рельсотрон скоро зарядится
            finish = saveRockets = true;
            usePulse = sniper;
            combo = 8;
            returnFire = 5.5; // выстрел важнее раннего рывка от ракеты: импульсный снаряд почти всегда один
        }
        if (steady && l.count[HEAVY] == far) { // подходит на дальность полного урона, а от штурмовика отходит заранее, чтобы не попасть под автопушки
            keep = 35000;
            rush = 800;
            rushTo = 10000;
            heavyAt = 14000;
            rushed = 0;
            burnFirst = stand = true;
            returnFire = 5.5;
        }
        if (steady && sniper) { // отходит от штурмовика и бережёт время для выстрелов
            keep = 35000;
            // Дальше 20 км от снаряда успевают уйти маневровыми; импульсной пушке нужно ещё ближе.
            hold = l.count[PULSE] ? 15000 : 20000;
            chargeTo = l.count[PULSE] ? 9000 : 6000;
            chargeFirst = l.count[PULSE] > 0; // оглушить проще с малой дистанции
            if (!l.count[PULSE]) gunRadar = 1;
            returnFire = 5.5; // не только убегает, но и отстреливается
            stand = l.count[PULSE] == 0 || ace;
            if (ace) { // ракетами по одной сбивает штурмовику разгон
                salvo = 1;
                launchEvery = 7;
                launchRange = fleeRange = 22000;
            }
        }
    } else if (l.count[CANNON] && tubes < 4) { // идёт вплотную
        standoff = 2000;
        chase = true;
        if (steady) cannonFire = 5, launchUnder = true; // стреляет и пускает ракеты между рывками
        if (steady) rush = 700; // новичок подходит короткими рывками и долго висит под рельсотроном
        burnTime = 5;
        cruise = 700;
        gentle = 0.4;
        laserUse = std::max(laserUse, 0.7);
        launchRange = 15000;
        if (single) salvo = 1, launchEvery = 7, launchRange = 22000;
    } else { // залпы с подсветкой радаром
        standoff = 16000;
        if (steady && l.count[MISSILE] > 2) { // от штурмовика отходит, чтобы успеть перезарядить шахты
            keep = 35000;
            fleeRange = 25000;
            if (ace) salvo = 1, launchEvery = 2; // чередой: пока цель уходит от одной ракеты, подлетает следующая
        }
        if (steady && l.count[ANTIRAD] && l.count[CANNON]) { // от автопушек отходит, а лишние противорадарные меняет на обычные
            keep = 35000;
            swapRockets = true;
        }
        radarShot = l.count[ANTIRAD] == 0;
        pause = l.count[ANTIRAD] ? 10 : 0;
    }
}

// Тихий подход: разгон, дальше по инерции в тишине. Годится любому кораблю, но дистанция у каждого своя.
void Pilot::sneak(const Loadout& l) {
    const int tubes = l.count[MISSILE] + l.count[ANTIRAD];
    if (rush <= 0) {
        rush = 700;
        rushTo = l.count[PULSE] ? 14000 : l.count[RAIL] ? 10000 : l.count[CANNON] ? 4000 : 12000;
        // Рельсотроном отбивается и на подходе, остальным к автопушкам приближаться незачем.
        wary = l.count[PULSE] || !l.count[RAIL];
        keep = 35000;
    }
    glide = 100;
    hold = chargeTo = 0; // подход в тишине сам решает, где остановиться
    if (tubes >= 4) radarShot = false; // подсветка выдала бы
}

void Pilot::control(const Combat& c, double dt, Input& in, Command& cmd) {
    decide(c, dt, in, cmd);
    if (reaction <= 0) return;
    queue.push_back({c.t, in, cmd, engage, engageMissile});
    in = {};
    cmd = {};
    if (queue.front().t > c.t - reaction) return;
    in = queue.front().in;
    cmd = queue.front().cmd;
    const int aimed = queue.front().engage;
    const bool rocket = queue.front().atMissile;
    queue.pop_front();
    if (steady && aimed >= 0) { // решение запоздало, но нос ведёт цель по её нынешнему месту
        in.face = c.aim(side, aimed, rocket);
        cmd.weapon = aimed;
        cmd.atMissile = rocket;
        cmd.fire = c.inCone(side, aimed, rocket);
    }
}

void Pilot::decide(const Combat& c, double dt, Input& in, Command& cmd) {
    in = {};
    cmd = {};
    engage = -1;
    engageMissile = false;
    const Fighter& me = c.f[side];
    const Sim& s = *me.ship;
    if (!me.alive) return;
    sinceLaunch += dt;
    sinceDecoy += dt;
    burnLeft -= dt;
    radarLeft -= dt;
    gunIn -= dt;
    jink -= dt;
    fired = c.underFire(side) ? 6 : fired - dt;
    if (fired <= 0) jink = -10; // обстрел кончился, в следующий раз выберем сторону заново
    lost = me.track.live ? 0 : lost + dt;
    pressed -= dt;
    const Vec3 up = normalize(s.s.r), vs = s.surfVel();
    const State foe = c.predicted(side);
    const Vec3 to = foe.r - s.s.r, dir = normalize(to);
    const double dist = length(to), clear = s.clearance(), vv = dot(vs, up);

    // Самая опасная ракета.
    const Missile* th = nullptr;
    for (auto& m : c.missiles)
        if (m.owner != side && m.seen[side]) {
            const Vec3 r = s.s.r - m.s.r;
            const double cl = dot(m.s.v - s.s.v, normalize(r)), tg = cl > 50 ? length(r) / cl : 1e9;
            // Обманутая ловушкой важна, только если других нет.
            if (tg < 20 && (!th || (m.decoy < 0) > (th->decoy < 0) || ((m.decoy < 0) == (th->decoy < 0) && tg < th->tgo))) th = &m;
        }
    // Отстреливается: орудие готово, цель видна и по ней есть смысл стрелять.
    const bool stunned = c.f[1 - side].stun > 0;
    const bool comboReady = combo <= 0 || !me.has(RAIL) || me.ammo(RAIL) == 0 || me.gunWait(RAIL) < combo;
    const bool pulseReady = useGun && usePulse && me.track.live && me.has(PULSE) && me.gunWait(PULSE) < 1 && me.ammo(PULSE) > 0 && dist < pulseAt && !stunned && me.heat < 0.8 && comboReady;
    const bool burnReady = burnFirst && useGun && me.track.live && me.has(HEAVY) && !me.heavyDrained && (me.heavyCharge > 0.9 || beaming) && dist < heavyAt && me.heat < 0.8;
    const bool ready = pulseReady || burnReady || (useGun && me.track.live && me.has(RAIL) && me.gunWait(RAIL) < 1 && me.ammo(RAIL) > 0 && dist < gunRange && me.heat < 0.8
        && (!me.track.burning || c.f[1 - side].stun > 0 || (dist < std::min(pressRange, fleePress) && me.ammo(RAIL) > 4)));
    Vec3 want, slide; // куда ускоряться маршевым и холодным газом
    hide = calm = false;
    const Missile* burnAt = nullptr;
    bool close = false;
    // Полёт у спутника: держим высоту и умеренную скорость, иначе бой уйдёт с орбиты.
    double ahead = clear;
    for (double tt : {2.0, 5.0, 9.0, 14.0, 20.0}) {
        const Vec3 p = s.s.r + s.s.v * tt;
        ahead = std::min(ahead, length(p) - s.cur().radius - s.groundHeight(p, s.t + tt));
    }
    const bool low = ahead < 700;
    // Издалека ракеты почти так же опасны, а рельсотрон оттуда мажет: стоять под обстрелом невыгодно.
    if (chargeTo > 0 && (chargeFirst || (th && dist > 27000)) && c.f[1 - side].tubes.size() > 2 && c.f[1 - side].load.count[CANNON] < 2) charging = true;
    if (!evade) th = nullptr;
    if (me.painted) paintedAt = c.t;
    if (!th && swapRockets && me.missiles(ANTIRAD) > 0 && c.t - paintedAt > 20) cmd.load = MISSILE;
    // С двумя видами ракет против автопушек: отходит и пускает их чередой, как ракетчик.
    const bool chain = swapRockets && c.f[1 - side].load.count[CANNON] > 1;
    const bool good = me.track.known && me.track.error < 2500;
    // Противорадарную пускаем, только пока радар противника включён.
    int rocket = me.painted && me.loaded(ANTIRAD) ? ANTIRAD : MISSILE;
    // Второй вид ракет вдогонку: вместе их труднее отбить.
    const int other = lastRocket == ANTIRAD ? MISSILE : ANTIRAD;
    const bool follow = mixed && sinceLaunch > 1 && sinceLaunch < 8 && me.loaded(other) > 0 && (other == MISSILE || me.painted);
    if (follow) rocket = other;
    const double rush = charging ? 700 : this->rush, rushTo = charging ? chargeTo : this->rushTo;
    // Рывок к цели: меньше времени на 6–30 км, где достаёт рельсотрон, и тормозит так, чтобы не проскочить.
    const bool rushing = rush > 0 && !(wary && c.f[1 - side].load.count[CANNON] > 1) && me.track.known && lost < 20 && dist > rushTo;
    const double speed = length(vs), alt = clampd((3500 - clear) / 4000, -1, 1);
    // Штурмовик идёт вплотную (класс корабля виден): отходим, далеко по цели с тягой не стреляем, ракеты бережём для близкой дистанции.
    const double opening = dot(foe.v - s.s.v, dir);
    if (!th && keep > 0 && me.track.live && c.f[1 - side].load.count[CANNON] >= scare && dist < keep && opening < -rushed) pressed = 15;
    const double every = chain ? 2 : launchEvery, fleeRange = chain ? 25000 : this->fleeRange;
    const bool flees = pressed > 0;
    const bool holding = hold > 0 && !charging && me.track.known && c.f[1 - side].load.count[CANNON] < 2; // от штурмовика не держится, а убегает
    const double press = flees ? std::min(pressRange, fleePress) : pressRange;
    const bool finishing = finish && stunned; // цель не увернётся и не бросит ловушку
    if ((!th || launchUnder) && !low && good && dist < (finishing ? 28000 : flees ? std::min(launchRange, fleeRange) : launchRange) && dist > 3000 && (sinceLaunch > every || follow || (finishing && sinceLaunch > 1)) && (!saveRockets || finishing || me.ammo(PULSE) == 0) && me.loaded(rocket) > 0) {
        mood = "пуск";
        cmd.launch = true;
        cmd.weapon = rocket;
        cmd.salvo = finishing ? 0 : chain ? 1 : salvo;
        sinceLaunch = follow ? 8 : 0;
        lastRocket = rocket;
        if (!th) burnLeft = 3; // меняем курс: по пуску нас заметили
        burnDir = normalize(cross(dir, up) * (int(c.t) % 2 ? 1.0 : -1.0) + up * alt * 0.5);
    }
    // Опытный вблизи не прерывает стрельбу ради рывков и держит нос на цели.
    const bool gunfight = useGun && dist < (rush > 0 ? std::min(cannonRange, rushTo * 1.3) : cannonRange) && me.track.live && me.has(CANNON) && me.heat < 0.8;
    if (low && (ahead < 100 || !th)) {
        mood = "от земли";
        const Vec3 flat = vs - up * vv;
        want = normalize(up - flat * (length(flat) > 500 ? 0.0012 : 0.0));
    } else if (th) {
        mood = "уклонение";
        const Vec3 r = s.s.r - th->s.r, los = normalize(r);
        const double cl = dot(th->s.v - s.s.v, los), tg = length(r) / std::max(50.0, cl);
        // Сторону выбираем одну на весь залп: разворот между ракетами возвращает корабль под следующую.
        if (c.t - calmAt > 4) {
            Vec3 flat = vs - los * dot(vs, los);
            if (length(flat) < 20) flat = cross(los, up);
            flat = flat - up * dot(flat, up);
            // Набрали много скорости — уклоняемся в обратную сторону, иначе унесёт от спутника.
            dodge = normalize(flat) * (length(flat) > 300 ? -1.0 : 1.0);
            const double roll = std::sin(c.t * 12.9898 + side * 78.233) * 43758.5453;
            luck = roll - std::floor(roll);
        }
        const Vec3 across = dodge + up * (ahead < 2500 ? 0.7 : vv > 150 ? -0.5 : 0.0);
        const Vec3 lat = normalize(normalize(across - los * dot(across, los)) + los * breakAway);
        // Нос поперёк заранее, ловушка без тяги, потом короткий рывок до самого удара. Ракету, ушедшую на ловушку, не боимся.
        slide = lat;
        hide = true;
        calmAt = c.t;
        if (tg < decoyAt && tg > 2.5 && useDecoys && me.decoys > 0 && me.decoyWait <= 0 && sinceDecoy > 2.2) {
            cmd.decoy = true;
            sinceDecoy = 0;
        }
        // Две ракеты ещё можно встретить лазером, от залпа крупнее уклоняемся старательнее.
        int coming = 0;
        for (auto& m : c.missiles) coming += m.owner != side && m.seen[side] && m.decoy < 0;
        const bool beat = me.has(LASER) && coming <= 2;
        const double skill = beat ? this->skill : std::max(this->skill, salvoSkill);
        if (tg < breakAt && th->decoy < 0 && luck < skill) {
            want = lat;
            hide = false;
        } else if (th->decoy < 0 && useGun && me.has(LASER) && luck < skill + (1 - skill) * laserUse && !me.drained) {
            burnAt = th; // встречает лазером: нос на ракету вместо рывка
        } else if (tg > breakAt && th->decoy < 0 && useGun && me.has(HEAVY) && !me.heavyDrained && luck < skill) {
            burnAt = th; // тяжёлым — издалека, до рывка
        }
        // До рывка ещё есть время: не ждём ракету, а продолжаем сближаться.
        if (charging && hide && !burnAt && tg > breakAt + 2 && dist > chargeTo && dot(s.s.v - foe.v, dir) < 700) {
            want = normalize(dir + up * (ahead < 2500 ? 0.4 : 0.0));
            hide = false;
        }
        if (cannonFire > 0 && gunfight && tg > cannonFire) { // автопушкой — до самого рывка
            mood = "отстрел";
            hide = false;
            burnAt = nullptr;
            want = {};
            close = true;
        }
        if (returnFire > 0 && ready && tg > returnFire) {
            mood = "отстрел";
            hide = false;
            burnAt = nullptr;
            want = {};
        }
    } else {
        // Рельсотрон заряжен и цель видна: выстрел важнее манёвра. Пока он заряжается, отходим.
        const bool shoot = keep > 0 && useGun && me.track.live && me.has(RAIL) && me.gunWait(RAIL) < 1.5 && me.ammo(RAIL) > 0 && dist < gunRange && me.heat < 0.8
            && (!me.track.burning || c.f[1 - side].stun > 0 || (dist < press && me.ammo(RAIL) > 4));
        if ((shoot || pulseReady || burnReady) && !cmd.launch) {
            mood = "выстрел";
            burnLeft = 0;
        } else if (holding && lost < 60 && !cmd.launch && [&] {
                       // Скорость сближения тем меньше, чем ближе выгодная дистанция. Мелкие отклонения терпим: без тяги можно стрелять и прятаться.
                       const double off = clampd((dist - hold) / 15, -holdSpeed, holdSpeed) + opening;
                       return shifting = std::fabs(off) > (shifting ? 40 : 130);
                   }()) {
            const double off = clampd((dist - hold) / 15, -holdSpeed, holdSpeed) + opening;
            mood = off > 0 ? "сближение" : "отход";
            const Vec3 along = normalize(dir * (off > 0 ? 1.0 : -1.0) + up * alt * 0.4 + normalize(cross(dir, up)) * (std::fmod(c.t + 5 * side, 14.0) < 7 ? 0.3 : -0.3));
            want = speed > flee && dot(vs, along) > 0 ? normalize(along - vs * (dot(vs, along) / dot(vs, vs))) : along;
            burnLeft = 0;
        } else if (flees && me.track.known && lost < 20 && dist < keep && opening < fleeAt && !cmd.launch) {
            mood = "отход";
            const Vec3 away = normalize(dir * -1.0 + up * alt * 0.4 + normalize(cross(dir, up)) * (std::fmod(c.t + 5 * side, 14.0) < 7 ? 0.3 : -0.3));
            want = speed > flee && dot(vs, away) > 0 ? normalize(away - vs * (dot(vs, away) / dot(vs, vs))) : away;
            burnLeft = 0;
        } else if (steady && gunfight && !cmd.launch) {
            mood = "ближний бой";
            close = true;
            burnLeft = 0;
        } else if (rushing && !cmd.launch) {
            mood = "рывок к цели";
            const double brakes = 0.6 * s.ship.maxAccelG * G0 * (1 - c.par.engineLoss * me.damage[SYS_ENGINE]);
            const Vec3 flank = normalize(cross(dir, up)) * (std::fmod(c.t + 5 * side, 14.0) < 7 ? 1.0 : -1.0);
            const Vec3 need = dir * std::min(rush, std::sqrt(2 * brakes * (dist - rushTo * 0.5))) - (s.s.v - foe.v);
            gliding = glide > 0 && length(need) < (gliding ? glide * 2 : glide);
            if (gliding) mood = "тихий подход";
            else want = normalize(need + (flank + up * alt * 0.5) * std::max(glide > 0 ? 0.0 : 120.0, length(need) * 0.5));
            burnLeft = 0;
        } else if (burnLeft > 0) {
            want = burnDir;
            calm = sinceLaunch > 3;
        } else if (speed > cruise + (chase ? 250 : 20)) {
            mood = "торможение";
            want = -normalize(vs);
        } else if (clear > 9000 && vv > -30) {
            mood = "снижение";
            want = normalize(-up - vs * 0.002);
        } else if (gunfight) {
            mood = "ближний бой"; // нос на цель, корабль смещается вбок маневровыми
            close = true;
        } else if ((!holding || lost > 60) && lost < 120 && (pulse -= dt) < 0) {
            // Не висим: каждые несколько секунд короткий рывок с новым курсом — вперёд, вбок или прочь, если подошли вплотную.
            mood = "атака";
            side2 = std::sin(c.t * 5 + side) > 0 ? 1 : -1;
            const Vec3 flat = normalize(dir - up * dot(dir, up)), flank = cross(flat, up) * side2;
            const double ahead2 = dist > standoff ? 1.0 : dist < standoff * 0.6 ? -1.0 : 0.0;
            burnDir = flat * ahead2 + flank * 0.8 + up * alt;
            const Vec3 vflat = vs - up * vv;
            if (length(vflat) > cruise * 0.8) burnDir = burnDir - vflat * (1.5 / cruise); // гасим набранное
            if (chase) { // нужная скорость относительно цели: к ней, тем медленнее, чем ближе
                const Vec3 rel = s.s.v - foe.v;
                const Vec3 need = dir * clampd((dist - standoff) / 25, -200, cruise) - rel;
                burnDir = need - up * dot(need, up) + (flank * 0.3 + up * alt) * std::max(60.0, length(need) * 0.5);
            }
            burnDir = normalize(burnDir);
            burnLeft = burnTime;
            pulse = pause + 2 + 2 * std::fabs(std::sin(c.t * 3));
            want = burnDir;
        } else {
            mood = "дрейф";
            if (lost > searchAfter && radarLeft < -searchEvery) radarLeft = 4;
        }
    }
    // По нам стреляют из рельсотрона: рывки вбок. Последние секунды до ракеты важнее.
    const bool shotAt = evade && fired > 0 && !(stand && ready) && !(rush > 0 && dist > rushTo && !th) && !low && !(steady && close) && (!th || length(s.s.r - th->s.r) > 15000);
    if (shotAt) {
        // Сторону держим весь обстрел: разворот кормой вперёд занял бы дольше, чем летит снаряд.
        if (jink < -5) {
            side2 = std::sin(c.t * 7) > 0 ? 1 : -1;
            jinkDir = cross(dir, up) * side2 + up * (ahead < 2500 ? 0.7 : 0.2);
            if (length(vs) > cruise * 0.7 && dot(jinkDir, vs) > 0) jinkDir = jinkDir - vs * (2 * dot(jinkDir, vs) / dot(vs, vs));
            jinkDir = normalize(jinkDir);
            jink = 3;
        } else if (jink < -jinkPause) jink = 3;
        want = jink > 0 ? jinkDir : Vec3{};
        hide = calm = false;
    }
    // Кто крадётся без тяги, летит предсказуемо: осветить радаром на время выстрела — и рельсотрон достанет.
    if (gunRadar > 0 && useGun && me.has(RAIL) && me.gunWait(RAIL) < 1 && dist < gunRange && me.heat < 0.8 && (lost > gunRadar || me.track.byRadar)) radarLeft = std::max(radarLeft, 0.5);
    if (radarShot)
        for (auto& m : c.missiles)
            if (m.owner == side && m.decoy < 0) radarLeft = std::max(radarLeft, 0.5);
    for (auto& m : c.missiles) // на радар идёт ракета — гасим его
        if (m.owner != side && m.antirad && m.seen[side]) radarLeft = std::min(radarLeft, 0.0);
    cmd.radar = radarLeft > 0;
    cmd.silent = useSilent && !me.painted && length(want) < 0.1 && !cmd.radar && (!th || hide) && me.heat < 0.9;
    if (length(want) > 0.1) {
        in.hold = Hold::Face;
        in.face = want;
        const double al = dot(s.forward(), normalize(want));
        in.throttle = al > 0.9 ? (shotAt ? 0.4 : calm ? gentle : 1) : 0;
        if (low) in.rcs = s.q.conj().rotate(up);
    } else if (burnAt) {
        in.hold = Hold::Face;
        in.face = burnAt->s.r - s.s.r;
        cmd.weapon = engage = me.has(LASER) ? LASER : HEAVY;
        cmd.atMissile = engageMissile = true;
        cmd.fire = length(in.face) < c.range(engage);
        cmd.silent = false;
    } else if (hide) {
        in.hold = Hold::Face; // нос держим по направлению следующего рывка
        in.face = slide;
        in.rcs = s.q.conj().rotate(slide);
    } else if (shotAt) {
        in.hold = Hold::Face; // нос держим поперёк, чтобы следующий рывок начался сразу
        in.face = jinkDir;
    } else if (me.track.known) {
        in.hold = Hold::Face;
        in.face = dir;
        if (close) {
            in.rcs = {std::sin(c.t * 0.9 + side) > 0 ? 1.0 : -1.0, std::sin(c.t * 0.6) > 0 ? 0.7 : -0.7, dist > 3000 ? -1.0 : 0.5};
            in.face = c.aim(side, CANNON);
            cmd.weapon = engage = CANNON;
            cmd.fire = c.inCone(side, CANNON);
        } else if (useGun && me.track.live && me.heat < 0.8 && !cmd.launch) {
            // Импульсной пушкой глушим, рельсотроном бьём того, кто летит без тяги или оглушён, лазером — когда заряжен.
            // Опытный близкую цель обстреливает и на тяге, но последние снаряды бережёт для верного выстрела.
            const bool idle = !me.track.burning || c.f[1 - side].stun > 0 || (dist < (pressed > 0 ? std::min(pressRange, fleePress) : pressRange) && me.ammo(RAIL) > 4);
            int w = -1;
            if (me.has(RAIL) && dist < gunRange && idle && me.gunWait(RAIL) <= 0) w = RAIL;
            if (me.has(PULSE) && dist < pulseAt && comboReady && c.f[1 - side].stun <= 0 && me.gunWait(PULSE) <= 0) w = PULSE;
            if (w < 0 && me.has(HEAVY) && dist < heavyAt && !me.heavyDrained && (me.heavyCharge > 0.9 || beaming)) w = HEAVY;
            if (w < 0 && me.has(LASER) && !me.has(CANNON) && c.spot(LASER, dist) > 0.2 && !me.drained && (me.charge > 0.6 || beaming)) w = LASER;
            beaming = w == HEAVY || w == LASER;
            if (w >= 0) {
                in.face = c.aim(side, w);
                cmd.weapon = engage = w;
                if ((gunIn <= 0 || w != RAIL) && c.inCone(side, w)) {
                    cmd.fire = true;
                    if (w == RAIL) gunIn = gunEvery;
                }
            }
        }
    }
    // На виду по прямой не летим: рельсотрон достаёт издалека. Но смещаемся не всё время, и в паузу в нас можно попасть.
    if (!cmd.silent && !close && !low && length(in.rcs) < 0.05 && dist < c.par.slugRange && std::fmod(c.t + 3 * side, 11.0) < 11 * weave) {
        const double turn = std::floor((c.t + 3 * side) / 11) * 2.4; // в каждую смену своё направление
        in.rcs = {std::cos(turn), std::sin(turn), 0};
    }
}
} // namespace sim
