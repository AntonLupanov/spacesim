#include "combat.h"

namespace sim {
Combat::Combat(Sim& player, const CombatParams& p, uint32_t seed) : par(p), enemy(player.terrain), rng(seed) {
    enemy.t = player.t;
    enemy.ship = player.ship;
    enemy.startCanyonApproach(25000, 4000);
    // Противник идёт навстречу, вдоль ущелья к его началу.
    enemy.s.v = -enemy.s.v;
    enemy.q = Quat::lookAlong(enemy.s.v, enemy.s.r);
    f[0].ship = &player;
    f[1].ship = &enemy;
    for (int i = 0; i < 2; ++i) {
        f[i].missiles = i && p.foeMissiles >= 0 ? p.foeMissiles : p.missiles;
        f[i].decoys = i && p.foeDecoys >= 0 ? p.foeDecoys : p.decoys;
        f[i].kaz = p.kaz;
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

double Combat::maxWarp() const {
    if (over()) return 100000;
    for (auto& m : missiles) if (m.seen[0]) return 1;
    return f[0].track.live ? 2 : 4;
}

void Combat::prepare(int side, Input& in, const Command& c, double dt) {
    Fighter& a = f[side];
    a.reload = std::max(0.0, a.reload - dt);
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
        in.rcs = in.rcs * std::min(1.0, par.coldGasG / a.ship->ship.rcsAccelG);
    } else {
        a.heat = std::max(0.0, a.heat - dt / par.coolTime * (1 - 0.7 * a.damage[SYS_RADIATOR]));
    }
    in.throttle *= 1 - 0.8 * a.damage[SYS_ENGINE];
    a.throttle = a.ship->propellant > 0 ? in.throttle : 0;
    double see = a.silent ? par.seeSilent : par.seeIdle * (1 + a.heat); // сброс тепла заметнее
    if (length(in.rcs) > 0.05 && !a.silent) see = std::max(see, par.seeIdle * 1.2);
    if (a.throttle > 0) see = std::max(see, par.seeEngine * (0.5 + 0.5 * a.throttle));
    if (a.radar) see = std::max(see, par.seeRadar);
    a.signature = see;

    if (c.decoy && a.decoys > 0 && a.alive) {
        --a.decoys;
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
        int seen = 0, fooled = 0;
        for (Missile& m : missiles)
            if (m.owner != side && m.decoy < 0 && length(m.s.r - d.s.r) < par.seekerEngine) {
                ++seen;
                if (rnd() < chance) {
                    m.decoy = d.id;
                    m.lure = d.s;
                    ++fooled;
                }
            }
        if (seen) say(side, fooled ? "fooled" : "resisted", a.throttle > 0.05, d.s.r);
    }
    if (c.launch && a.missiles > 0 && a.reload <= 0 && a.alive && a.damage[SYS_LAUNCHER] < 0.8 && a.track.known) {
        --a.missiles;
        a.reload = par.reload;
        Missile m;
        m.id = nextId++;
        m.owner = side;
        m.s = a.ship->s;
        m.s.v += a.ship->q.rotate({0, -1, 0}) * 20;
        m.dv = par.missileDv * (1 + par.missileSpread * (2 * rnd() - 1));
        m.seen[side] = true;
        missiles.push_back(m);
        say(side, "launch", a.missiles, m.s.r);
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
        if (see) {
            if (!k.told) say(i, "contact", dist, b.ship->s.r);
            k.told = true;
            k.known = k.live = true;
            k.s = b.ship->s;
            k.seen = t;
            k.blind = k.exposed = k.error = 0;
            k.burning = b.throttle > 0;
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
        m.guided = f[m.owner].track.live || (length(m.s.r - b.ship->s.r) < range && lineOfSight(m.s.r, b.ship->s.r));
    }
}

void Combat::hit(int side, const Missile& m, double speed) {
    Fighter& a = f[side];
    if (a.kaz <= 0) {
        a.hull = 0;
        a.alive = false;
        say(side, "direct", speed, a.ship->s.r);
        return;
    }
    --a.kaz;
    const double e = par.debris * (speed / 2000) * (speed / 2000);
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
        if (m.decoy >= 0) {
            const Decoy* d = nullptr;
            for (auto& x : decoys) if (x.id == m.decoy) d = &x;
            if (d) m.lure = d->s;
            else m.lure = propagate(mu, m.lure, dt);
            target = m.lure;
        }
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
        } else if (m.tgo < 1e8) { // гасим промах, который получится без поправок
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
    for (int i = 0; i < 2; ++i)
        if (f[i].alive && f[i].ship->status == Status::Crashed) {
            f[i].alive = false;
            say(i, "crash", f[i].ship->impactSpeed, f[i].ship->s.r);
        }
    if (!f[0].alive || !f[1].alive) winner = f[0].alive ? 0 : 1;
    else if (missiles.empty() && f[0].missiles + f[1].missiles == 0) winner = 2; // стрелять больше нечем
    else if (f[0].ship->body != ENCELADUS || enemy.body != ENCELADUS || length(f[0].ship->s.r - enemy.s.r) > par.escapeRange) winner = 2;
}

void Pilot::control(const Combat& c, double dt, Input& in, Command& cmd) {
    decide(c, dt, in, cmd);
    if (reaction <= 0) return;
    queue.push_back({c.t, in, cmd});
    in = {};
    cmd = {};
    if (queue.front().t > c.t - reaction) return;
    in = queue.front().in;
    cmd = queue.front().cmd;
    queue.pop_front();
}

void Pilot::decide(const Combat& c, double dt, Input& in, Command& cmd) {
    in = {};
    cmd = {};
    const Fighter& me = c.f[side];
    const Sim& s = *me.ship;
    if (!me.alive) return;
    sinceLaunch += dt;
    sinceDecoy += dt;
    burnLeft -= dt;
    radarLeft -= dt;
    lost = me.track.live ? 0 : lost + dt;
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
            if (tg < 20 && (!th || tg < th->tgo)) th = &m;
        }
    Vec3 want, slide; // куда ускоряться маршевым и холодным газом
    hide = false;
    // Полёт у спутника: держим высоту и умеренную скорость, иначе бой уйдёт с орбиты.
    double ahead = clear;
    for (double tt : {2.0, 5.0, 9.0, 14.0, 20.0}) {
        const Vec3 p = s.s.r + s.s.v * tt;
        ahead = std::min(ahead, length(p) - s.cur().radius - s.groundHeight(p, s.t + tt));
    }
    const bool low = ahead < 700;
    if (!evade) th = nullptr;
    if (low && (ahead < 100 || !th)) {
        mood = "от земли";
        const Vec3 flat = vs - up * vv;
        want = normalize(up - flat * (length(flat) > 500 ? 0.0012 : 0.0));
    } else if (th) {
        mood = "уклонение";
        const Vec3 r = s.s.r - th->s.r, los = normalize(r);
        const double cl = dot(th->s.v - s.s.v, los), tg = length(r) / std::max(50.0, cl);
        Vec3 lat = vs - los * dot(vs, los);
        if (length(lat) < 20) lat = cross(los, up);
        // Набрали много скорости — уклоняемся в обратную сторону, иначе унесёт от спутника.
        const Vec3 flat = lat - up * dot(lat, up);
        // Сторону не меняем до конца манёвра: разворот на полпути возвращает корабль под ракету.
        if (threat != th->id) {
            threat = th->id;
            brake = length(flat) > 300;
        }
        lat = normalize(flat) * (brake ? -1.0 : 1.0) + up * (ahead < 2500 ? 0.7 : vv > 150 ? -0.5 : 0.0) + los * 0.4; // вбок и от ракеты: слабее удар обломков
        want = normalize(lat);
        if (tg < decoyAt && tg > 0.8 && useDecoys && me.decoys > 0 && sinceDecoy > 2.2) {
            cmd.decoy = true;
            sinceDecoy = 0;
        }
        // Короткий рывок сбивает расчёт, потом тишина: ракета летит туда, где нас уже нет, а холодный газ уводит ещё дальше.
        if (useSilent && tg < hideAt && me.heat < 0.85 && !me.overheated) {
            hide = true;
            slide = want;
            want = {};
        }
        if (coastDecoy && sinceDecoy < 1.2) want = {}; // без тяги нас труднее отличить от ловушки
    } else {
        const bool good = me.track.known && me.track.error < 2500;
        const double speed = length(vs), alt = clampd((3500 - clear) / 4000, -1, 1);
        if (good && dist < 60000 && dist > 3000 && sinceLaunch > launchEvery && me.missiles > 0) {
            mood = "пуск";
            cmd.launch = true;
            sinceLaunch = 0;
            burnLeft = 3; // меняем курс: по пуску нас заметили
            burnDir = normalize(cross(dir, up) * (int(c.t) % 2 ? 1.0 : -1.0) + up * alt * 0.5);
        }
        if (burnLeft > 0) {
            want = burnDir;
        } else if (speed > 420) {
            mood = "торможение";
            want = -normalize(vs);
        } else if (clear > 9000 && vv > -30) {
            mood = "снижение";
            want = normalize(-up - vs * 0.002);
        } else if (dist > standoff && dot(vs, dir) < 180 && lost < 120) {
            mood = "сближение";
            const Vec3 flat = dir - up * dot(dir, up);
            want = normalize(flat + up * alt);
        } else {
            mood = "дрейф";
            if (lost > 45 && radarLeft < -40) radarLeft = 4;
        }
    }
    cmd.radar = radarLeft > 0;
    cmd.silent = useSilent && length(want) < 0.1 && !cmd.radar && (!th || hide) && me.heat < 0.9;
    if (length(want) > 0.1) {
        in.hold = Hold::Face;
        in.face = want;
        const double al = dot(s.forward(), normalize(want));
        in.throttle = al > 0.9 ? 1 : 0;
        if (low) in.rcs = s.q.conj().rotate(up);
    } else if (hide) {
        in.hold = Hold::Face; // нос держим по направлению следующего рывка
        in.face = slide;
        in.rcs = s.q.conj().rotate(slide);
    } else if (me.track.known) {
        in.hold = Hold::Face;
        in.face = dir;
    }
}
} // namespace sim
