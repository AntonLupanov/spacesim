#include "../core/bot.h"
#include "../core/combat.h"
#include "../core/lod.h"
#include <chrono>
#include <cstdio>

using namespace sim;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("ОШИБКА %s:%d %s | ", __FILE__, __LINE__, #c); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

static State rk4(double mu, State s, double T, int n) {
    auto acc = [&](Vec3 r) { double l = length(r); return r * (-mu / (l * l * l)); };
    double h = T / n;
    for (int i = 0; i < n; ++i) {
        Vec3 k1r = s.v, k1v = acc(s.r), k2r = s.v + k1v * (h / 2), k2v = acc(s.r + k1r * (h / 2));
        Vec3 k3r = s.v + k2v * (h / 2), k3v = acc(s.r + k2r * (h / 2)), k4r = s.v + k3v * h, k4v = acc(s.r + k3r * h);
        s.r += (k1r + k2r * 2 + k3r * 2 + k4r) * (h / 6);
        s.v += (k1v + k2v * 2 + k3v * 2 + k4v) * (h / 6);
    }
    return s;
}

static void testOrbits() {
    const Body b = makeSaturnSystem()[ENCELADUS];
    const double r = b.radius + 8000, vc = std::sqrt(b.mu / r);
    for (double k : {0.8, 1.0, 1.2, 1.41, 1.4142135623730951, 1.6}) {
        State s{{r, 0, 0}, {10, vc * k * 0.3, -vc * k * 0.95}};
        for (double T : {500.0, 4000.0, -1500.0}) {
            State a = propagate(b.mu, s, T), n = rk4(b.mu, s, T, 60000);
            CHECK(length(a.r - n.r) < 0.01, "k=%g T=%g расхождение %g м", k, T, length(a.r - n.r));
            State back = propagate(b.mu, a, -T);
            CHECK(length(back.r - s.r) < 1e-3, "обратный ход %g м", length(back.r - s.r));
        }
    }
    State s{{r, 0, 0}, {0, 0, -vc}};
    double T = orbitInfo(b.mu, s).period;
    CHECK(length(propagate(b.mu, s, T * 1000).r - s.r) < 0.01, "1000 витков");
}

static void testRocket() {
    Sim m;
    m.startOrbit(TITAN, 500000);
    double dv0 = m.deltaV();
    CHECK(dv0 > 19000 && dv0 < 21000, "запас %g", dv0);
    Input in;
    in.throttle = 1;
    for (int i = 0; i < 600; ++i) m.step(1 / 60.0, in);
    double spent = dv0 - m.deltaV();
    CHECK(spent > 6 * G0 * 10 && spent < 6.3 * G0 * 10, "10 с при 6 g: %g м/с", spent);
}

static void testWarpEqualsRealtime() {
    Sim a, b;
    a.startOrbit(ENCELADUS, 20000);
    b.startOrbit(ENCELADUS, 20000);
    Input in;
    for (int i = 0; i < 60 * 600; ++i) a.step(1 / 60.0, in);
    for (int i = 0; i < 6; ++i) b.step(100, in);
    CHECK(length(a.s.r - b.s.r) < 0.01, "ускорение времени меняет орбиту на %g м", length(a.s.r - b.s.r));
}

static void testSoi() {
    Sim m;
    m.startOrbit(ENCELADUS, 10000);
    m.s.v = m.s.v * 2.2;
    Input in;
    auto global = [&] {
        if (m.body == SATURN) return m.s;
        State p = m.cur().relState(m.t);
        return State{p.r + m.s.r, p.v + m.s.v};
    };
    bool crossed = false;
    for (int i = 0; i < 20000 && !crossed; ++i) {
        State before = global();
        int was = m.body;
        m.step(1, in);
        if (m.body != was) {
            crossed = true;
            CHECK(length(global().r - before.r - before.v) < 5, "скачок положения %g м", length(global().r - before.r - before.v));
        }
    }
    CHECK(crossed && m.body == SATURN, "не вышли из сферы влияния");
}

static void testTerrain() {
    Sim m;
    const Terrain& t = *m.terrain;
    double lo = 1e9, hi = -1e9, maxStep = 0;
    for (int i = 0; i < 40000; ++i) {
        double z = 1 - 2 * (i + 0.5) / 40000, a = i * 2.399963;
        Vec3 d{std::sqrt(1 - z * z) * std::cos(a), z, std::sqrt(1 - z * z) * std::sin(a)};
        double h = t.height(d), h2 = t.height(normalize(d + Vec3{0.1 / t.radius(), 0, 0}));
        lo = std::min(lo, h);
        hi = std::max(hi, h);
        maxStep = std::max(maxStep, std::fabs(h - h2));
    }
    std::printf("рельеф: от %.0f до %.0f м, наибольший перепад на 10 см: %.2f м\n", lo, hi, maxStep);
    CHECK(lo > -3000 && hi < 5500, "размах рельефа");
    CHECK(maxStep < 1.0, "разрыв рельефа %g м", maxStep);
    double rim = 0, floor = 0;
    int n = 0;
    for (double s = 8000; s < 60000; s += 500, ++n) {
        floor += t.height(t.canyonDir(s, Terrain::canyonCenter(s)));
        rim += t.height(t.canyonDir(s, Terrain::canyonCenter(s) + 1700));
    }
    std::printf("ущелье: дно %.0f м, край %.0f м\n", floor / n, rim / n);
    CHECK(rim / n - floor / n > 1200, "ущелье мелкое");
}

static void testPatches() {
    Sim m;
    const Terrain& t = *m.terrain;
    // Нормали и порядок обхода смотрят наружу на всех гранях.
    for (int f = 0; f < 6; ++f) {
        PatchKey k{f, 3, 2, 5};
        PatchMesh p = buildPatch(t, k);
        auto V = [&](const std::vector<float>& a, int i) { return Vec3{a[i * 3], a[i * 3 + 1], a[i * 3 + 2]}; };
        Vec3 up = normalize(p.center);
        CHECK(dot(V(p.nrm, 500), up) > 0.2, "нормаль внутрь, грань %d", f);
        const auto& ix = patchIndices();
        Vec3 a = V(p.pos, ix[0]), b = V(p.pos, ix[1]), c = V(p.pos, ix[2]);
        CHECK(dot(cross(b - a, c - a), up) > 0, "обход внутрь, грань %d", f);
        CHECK(p.pos.size() == p.nrm.size(), "размеры");
        int mx = 0;
        for (int i : ix) mx = std::max(mx, i);
        CHECK(mx + 1 == int(p.pos.size() / 3), "индексы");
    }
    // Соседи одного уровня сходятся на общей границе.
    Vec3 a = patchDir({4, 6, 10, 7}, 1, 0.3), b = patchDir({4, 6, 11, 7}, 0, 0.3);
    CHECK(length(a - b) * t.radius() < 1e-6, "граница участков");
    // Переход между уровнями: вершины ребёнка со сдвигом morph лежат точно на поверхности родителя.
    const Vec3 d = t.canyonDir(30000, Terrain::canyonCenter(30000));
    PatchKey near{0, 9, 0, 0};
    double best = -1;
    for (int f = 0; f < 6; ++f)
        for (int y = 0; y < 512; ++y)
            for (int x = 0; x < 512; ++x) {
                PatchKey k{f, 9, x, y};
                double c = dot(patchDir(k, 0.5, 0.5), d);
                if (c > best) best = c, near = k;
            }
    PatchMesh par = buildPatch(t, near);
    double err = 0;
    for (int c = 0; c < 4; ++c) {
        PatchKey ck = near.child(c);
        PatchMesh ch = buildPatch(t, ck);
        const int N = PatchMesh::N, V = N + 1;
        auto P = [&](const PatchMesh& m, const std::vector<float>& a, int i) { (void)m; return Vec3{a[i * 3], a[i * 3 + 1], a[i * 3 + 2]}; };
        for (int j = 0; j < V; j += 2)
            for (int i = 0; i < V; i += 2) {
                Vec3 a = ch.center + P(ch, ch.pos, j * V + i) + P(ch, ch.morph, j * V + i);
                Vec3 b2 = par.center + P(par, par.pos, (j / 2 + (ck.y & 1) * N / 2) * V + i / 2 + (ck.x & 1) * N / 2);
                err = std::max(err, length(a - b2));
            }
    }
    CHECK(err < 0.01, "переход между уровнями рвётся на %g м", err);
    // Второй сдвиг приводит вершины внука на поверхность деда, и крутизна совпадает.
    double err2 = 0, errS = 0;
    for (int c = 0; c < 16; ++c) {
        PatchKey ck{near.face, near.level + 2, near.x * 4 + c % 4, near.y * 4 + c / 4};
        PatchMesh ch = buildPatch(t, ck);
        const int N = PatchMesh::N, V = N + 1;
        auto P = [&](const std::vector<float>& a, int i) { return Vec3{a[i * 3], a[i * 3 + 1], a[i * 3 + 2]}; };
        for (int j = 0; j < V; j += 4)
            for (int i = 0; i < V; i += 4) {
                const int q = j * V + i, o = (j / 4 + (ck.y & 3) * N / 4) * V + i / 4 + (ck.x & 3) * N / 4;
                err2 = std::max(err2, length(ch.center + P(ch.pos, q) + P(ch.morph, q) + P(ch.morph2, q) - par.center - P(par.pos, o)));
                errS = std::max(errS, std::fabs(double(ch.steep[q * 3 + 2] - par.steep[o * 3])));
            }
    }
    CHECK(err2 < 0.01, "переход через уровень рвётся на %g м", err2);
    CHECK(errS < 1e-4, "крутизна на разных уровнях расходится на %g", errS);
    auto t0 = std::chrono::steady_clock::now();
    const int cnt = 40;
    for (int i = 0; i < cnt; ++i) buildPatch(t, {near.face, 11, near.x * 4 + i % 4, near.y * 4 + i / 4 % 4});
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / cnt;
    std::printf("участок рельефа в ущелье строится за %.1f мс на одном ядре\n", ms);
}

static void testLanding() {
    Sim m;
    const Terrain& t = *m.terrain;
    const Body& b = m.cur();
    Vec3 d = t.canyonDir(30000, Terrain::canyonCenter(30000));
    auto drop = [&](double h) {
        m.status = Status::Flying;
        m.s.r = b.toInertial(d * (b.radius + t.height(d) + h), m.t);
        m.s.v = b.surfaceVel(m.s.r);
        m.q = Quat::lookAlong(b.toInertial(t.canyonDir(30010, 0) - t.canyonDir(30000, 0), m.t), m.s.r);
        m.w = {};
        Input in;
        for (int i = 0; i < 60 * 120 && m.status == Status::Flying; ++i) m.step(1 / 60.0, in);
    };
    drop(20);
    CHECK(m.status == Status::Landed, "мягкая посадка, удар %g м/с", m.impactSpeed);
    Vec3 f = b.toFixed(m.s.r, m.t);
    Input idle, lift;
    m.step(1000, idle);
    CHECK(length(b.toFixed(m.s.r, m.t) - f) < 1e-3, "корабль ползёт по поверхности");
    lift.rcs = {0, 1, 0};
    for (int i = 0; i < 300; ++i) m.step(1 / 60.0, lift);
    CHECK(m.status == Status::Flying && m.clearance() > 40, "взлёт, высота %g", m.clearance());
    drop(300);
    CHECK(m.status == Status::Crashed, "падение с 300 м должно разбить");
}

static void testBot() {
    Sim m;
    CanyonBot bot;
    double minClear = 1e9, s = 0, t = 0, below = 0, maxSide = 0, dv0 = m.deltaV(), maxErr = 0;
    while (m.t < 1500 && m.status == Status::Flying) {
        m.step(1 / 30.0, bot.control(m));
        m.terrain->canyonCoords(m.cur().toFixed(normalize(m.s.r), m.t), s, t);
        minClear = std::min(minClear, m.clearance());
        if (s > 12000) {
            below += m.altitude() < -900 ? 1 / 30.0 : 0;
            maxSide = std::max(maxSide, std::fabs(t - Terrain::canyonCenter(s)));
            maxErr = std::max(maxErr, std::fabs(m.altitude() - CanyonBot::targetAltitude(s, bot.floorClear)));
        }
        if (s > 60000) break;
    }
    std::printf("бот: %.0f с, в ущелье %.0f с, наименьшая высота над рельефом %.0f м, отход от оси %.0f м, потрачено %.0f м/с\n",
                m.t, below, minClear, maxSide, dv0 - m.deltaV());
    CHECK(s > 60000, "бот не долетел, s=%g, статус %d", s, int(m.status));
    CHECK(minClear > 100, "опасно низко: %g", minClear);
    CHECK(below > 300, "мало времени в ущелье");
}

static void testHold() {
    Sim m;
    m.startOrbit(ENCELADUS, 20000);
    Input in;
    in.hold = Hold::Retrograde;
    in.surfaceFrame = false;
    for (int i = 0; i < 60 * 8; ++i) m.step(1 / 60.0, in);
    CHECK(dot(m.forward(), normalize(m.s.v)) < -0.999, "разворот против скорости: %g", dot(m.forward(), normalize(m.s.v)));
}

static void testCombat() {
    Sim a;
    Combat c(a, {});
    const Body& e = a.cur();
    const Terrain& T = *a.terrain;
    auto P = [&](double s, double side, double alt) { return e.toInertial(T.canyonDir(s, side) * (e.radius + alt), a.t); };
    CHECK(c.lineOfSight(P(30000, 0, 9000), P(40000, 0, 9000)), "в открытом небе видно");
    CHECK(!c.lineOfSight(P(30000, 0, -1300), P(30000, 9000, 3000)), "стена ущелья закрывает");
    CHECK(!c.lineOfSight(P(30000, 0, 5000), P(230000, 0, 5000)), "горизонт закрывает");
    // Тихий режим: тебя видно только вблизи, но тепло копится; тяга сразу выдаёт.
    Input i0, i1;
    Command quiet, none;
    quiet.silent = true;
    c.step(1 / 60.0, i0, quiet, i1, none);
    CHECK(c.f[0].silent && c.f[0].signature == c.par.seeSilent, "тихий режим");
    i0.throttle = 1;
    c.step(1 / 60.0, i0, quiet, i1, none);
    CHECK(!c.f[0].silent && c.f[0].signature == c.par.seeEngine, "тяга выдаёт");
    i0.throttle = 0;
    for (int i = 0; i < 60 * 250 && !c.f[0].overheated; ++i) c.step(1 / 60.0, i0, quiet, i1, none);
    CHECK(c.f[0].overheated && !c.f[0].silent, "перегрев заканчивает тихий режим");
    // Уклонение без ловушек: рывок поперёк в последние 5 с спасает чаще всего, долгая тяга лишь ненамного лучше.
    auto dodge = [&](double range, double begin, double decoyAt = -1) {
        int saved = 0;
        for (int k = 0; k < 24; ++k) {
            Sim s(a.terrain);
            s.startCanyonApproach(-40000, 8000);
            CombatParams p;
            p.seeIdle = p.seeSilent = 1e6; // противник видит нас всё время: худший случай
            Combat d(s, p, uint32_t(k + 1));
            const Vec3 up = normalize(s.s.r), f = normalize(s.s.v - up * dot(s.s.v, up)), side = cross(f, up);
            const double ang = k * 6.2831853 / 24;
            d.enemy.s.r = normalize(s.s.r + (f * std::cos(ang) + side * std::sin(ang)) * range) * (length(s.s.r) + 4000);
            d.enemy.s.v = s.s.v + normalize(s.s.r - d.enemy.s.r) * 400; // в бою корабли обычно сближаются
            Input me, foe;
            Command none, fire;
            int left = 2; // ловушки бросаем парой, без тяги
            fire.launch = true;
            bool hit = false;
            while (d.t < 150 && (d.t < 2 || !d.missiles.empty())) {
                me = {};
                if (!d.missiles.empty()) {
                    const Vec3 r = s.s.r - d.missiles[0].s.r, l = normalize(r);
                    const double cl = dot(d.missiles[0].s.v - s.s.v, l);
                    me.hold = Hold::Face;
                    me.face = normalize(up - l * dot(up, l));
                    if (cl > 50 && length(r) / cl < begin && dot(s.forward(), me.face) > 0.9) me.throttle = 1;
                }
                Command my = none;
                if (!d.missiles.empty() && !d.missiles[0].boost && left > 0 && d.f[0].decoyWait <= 0) {
                    const Vec3 r = s.s.r - d.missiles[0].s.r;
                    const double cl = dot(d.missiles[0].s.v - s.s.v, normalize(r));
                    if (cl > 50 && length(r) / cl < decoyAt) { my.decoy = true; --left; }
                }
                d.step(1 / 60.0, me, my, foe, fire);
                fire.launch = false;
                for (auto& e : d.events) hit |= e.side == 0 && (e.kind == "debris" || e.kind == "direct");
                d.events.clear();
            }
            saved += !hit;
        }
        return saved;
    };
    const int idle = dodge(25000, 0), brk = dodge(25000, 5), tardy = dodge(25000, 1.5), longBurn = dodge(25000, 20);
    std::printf("уклонение без ловушек, из 24 с 25 км: ничего — %d, рывок последние 5 с — %d, 1,5 с — %d, тяга 20 с — %d\n", idle, brk, tardy, longBurn);
    CHECK(idle == 0 && brk >= 12 && tardy <= 3 && longBurn <= brk + 5, "уклонение: %d %d %d %d", idle, brk, tardy, longBurn);
    const int timely = dodge(25000, 0, 7), hasty = dodge(25000, 0, 18);
    std::printf("две ловушки без тяги, из 24: за 7 с — %d, за 18 с — %d\n", timely, hasty);
    CHECK(timely >= 16 && hasty >= 6 && hasty <= timely + 4, "ловушки: %d %d", timely, hasty);
    // Рельсотрон с 20 км: летящий без тяги получает почти всё, рывки вбок спасают.
    auto gun = [&](bool jink) {
        int shots = 0, hits = 0;
        for (int k = 0; k < 14; ++k) {
            Sim s(a.terrain);
            s.startCanyonApproach(-40000, 8000);
            CombatParams p;
            p.seeSilent = 1e6;
            Combat d(s, p, uint32_t(k + 1));
            const Vec3 fwd = normalize(s.s.v);
            d.enemy.s.r = normalize(s.s.r + fwd * 20000) * length(s.s.r);
            d.enemy.s.v = s.s.v;
            Input me, foe;
            Command fire, none;
            foe.hold = Hold::Up;
            while (d.t < 40 && !d.over()) {
                me.hold = Hold::Face;
                me.face = d.aim(0);
                fire.fire = d.t > 2;
                foe.throttle = jink && std::fmod(d.t, 3.7) < 2 ? 1 : 0;
                d.step(1 / 60.0, me, fire, foe, none);
                for (auto& e : d.events) {
                    shots += e.kind == "gun";
                    hits += e.kind == "slug";
                }
                d.events.clear();
            }
        }
        return 100 * hits / std::max(1, shots);
    };
    const int still = gun(false), moving = gun(true);
    std::printf("рельсотрон с 20 км: без тяги попадает %d%%, по рывкам %d%%\n", still, moving);
    CHECK(still >= 75 && moving <= 35, "рельсотрон: %d %d", still, moving);
    // Роли оружия: автопушка и лазер сильны вблизи и слабы вдали; вплотную лазер немного уступает пушке.
    auto harm = [&](int weapon, double range) { // доля корпуса за 5 с огня по цели без тяги
        Sim s(a.terrain);
        s.startCanyonApproach(-40000, 9000);
        CombatParams p;
        p.seeSilent = 1e6;
        Combat d(s, p, 3);
        d.enemy.s.r = normalize(s.s.r + normalize(s.s.v) * range) * length(s.s.r);
        d.enemy.s.v = s.s.v;
        Input me, foe;
        Command fire, none;
        fire.weapon = weapon;
        while (d.t < 7 + range / p.shellSpeed && !d.over()) {
            me.hold = Hold::Face;
            me.face = d.aim(0, weapon);
            fire.fire = d.t > 2 && d.t < 7;
            d.step(1 / 60.0, me, fire, foe, none);
        }
        return 1 - d.f[1].hull;
    };
    const double cannonNear = harm(CANNON, 2000), cannonFar = harm(CANNON, 10000), laser = harm(LASER, 2000), laserFar = harm(LASER, 7000);
    std::printf("урон кораблю за 5 с: автопушка с 2 км %.2f, с 10 км %.2f, лазер с 2 км %.2f, с 7 км %.2f\n", cannonNear, cannonFar, laser, laserFar);
    CHECK(cannonNear > 0.5 && cannonFar < 0.15 && laser > 0.6 * cannonNear && laser < cannonNear && laserFar < 0.2, "роли оружия: %g %g %g %g", cannonNear, cannonFar, laser, laserFar);
    // Активная защита: летящий прямо корабль сбивает большинство одиночных ракет. Противник при этом не висит.
    int down = 0, sent = 0;
    double coasting = 0, all = 0;
    for (int k = 0; k < 12; ++k) {
        Sim s(a.terrain);
        s.startCanyonApproach(-40000 + 1500 * k, 7000);
        CombatParams p;
        Combat d(s, p, uint32_t(k + 1));
        Pilot bot(1);
        bot.reaction = 1.5;
        Input me, foe;
        Command mine, his;
        while (d.t < 130 && !d.over()) {
            me.hold = Hold::Face;
            me.face = d.aim(0, LASER);
            mine.weapon = LASER;
            mine.fire = d.incoming(0) && length(d.incoming(0)->s.r - s.s.r) < d.par.laserRange;
            bot.control(d, 1 / 60.0, foe, his);
            d.step(1 / 60.0, me, mine, foe, his);
            coasting += d.f[1].throttle <= 0;
            all += 1;
            for (auto& e : d.events) {
                down += e.side == 0 && e.kind == "shotdown";
                sent += e.side == 1 && e.kind == "launch";
            }
            d.events.clear();
        }
    }
    std::printf("лазер против ракет: сбито %d из %d; противник без тяги %.0f%% времени\n", down, sent, 100 * coasting / all);
    CHECK(down * 10 >= sent * 6, "сбито %d из %d", down, sent);
    CHECK(coasting < all * 0.7, "противник висит без тяги");
    // Лазер и залп. Летим без тяги, стреляем лазером, как только ракета подошла. Два — отбиваем, три и больше — нет.
    // Тяжёлый: одна установка — одна ракета, потом долгая зарядка; две установки — две.
    int full[5] = {}, big[3][4] = {};
    double apart = 1e9;
    for (int guns = 1; guns <= 2; ++guns)
        for (int n = 1; n <= 3; ++n)
            for (int k = 0; k < 12; ++k) {
                Sim s(a.terrain);
                s.startCanyonApproach(-40000, 8000);
                CombatParams p;
                p.seeSilent = 1e6;
                Combat d(s, p, uint32_t(k + 1), Loadout::make(0, std::vector<int>(size_t(guns), HEAVY)), Loadout::make(2, {MISSILE, MISSILE, MISSILE, MISSILE}));
                const Vec3 up = normalize(s.s.r), f = normalize(s.s.v - up * dot(s.s.v, up)), side = cross(f, up);
                const double ang = k * 6.2831853 / 12;
                d.enemy.s.r = normalize(s.s.r + (f * std::cos(ang) + side * std::sin(ang)) * (15000 + 1000 * k)) * (length(s.s.r) + 3000);
                d.enemy.s.v = s.s.v + normalize(s.s.r - d.enemy.s.r) * 200;
                Input me, foe;
                Command mine, fire;
                fire.launch = mine.atMissile = true;
                fire.salvo = n;
                mine.weapon = HEAVY;
                while (d.t < 60 && (d.t < 1 || !d.missiles.empty())) {
                    me.hold = Hold::Face;
                    me.face = d.aim(0, HEAVY, true);
                    mine.fire = d.incoming(0);
                    d.step(1 / 60.0, me, mine, foe, fire);
                    fire.launch = false;
                }
                for (auto& e : d.events) big[guns][n] += e.side == 0 && e.kind == "shotdown";
            }
    std::printf("тяжёлый лазер сбил за 12 залпов из 1, 2 и 3 ракет: один — %d, %d, %d; два — %d, %d, %d\n", big[1][1], big[1][2], big[1][3], big[2][1], big[2][2], big[2][3]);
    CHECK(big[1][1] >= 10 && big[1][3] <= 14 && big[2][2] >= 18 && big[2][3] <= 26, "тяжёлый лазер по ракетам");
    for (int n = 1; n <= 4; ++n)
        for (int k = 0; k < 24; ++k) {
            Sim s(a.terrain);
            s.startCanyonApproach(-40000, 8000);
            CombatParams p;
            p.seeSilent = 1e6;
            const Loadout his = Loadout::make(2, {MISSILE, MISSILE, MISSILE, MISSILE});
            Combat d(s, p, uint32_t(k + 1), {}, his);
            const Vec3 up = normalize(s.s.r), f = normalize(s.s.v - up * dot(s.s.v, up)), side = cross(f, up);
            const double ang = k * 6.2831853 / 24;
            d.enemy.s.r = normalize(s.s.r + (f * std::cos(ang) + side * std::sin(ang)) * (15000 + 1000 * (k % 12))) * (length(s.s.r) + 3000);
            d.enemy.s.v = s.s.v + normalize(s.s.r - d.enemy.s.r) * 200;
            Input me, foe;
            Command mine, fire;
            fire.launch = true;
            fire.salvo = n;
            mine.weapon = LASER;
            int shot = 0;
            while (d.t < 60 && (d.t < 1 || !d.missiles.empty())) {
                me.hold = Hold::Face;
                me.face = d.aim(0, LASER);
                const Missile* inc = d.incoming(0);
                mine.fire = inc && inc->tgo < 3.4 - 0.3; // человек нажимает на 0,3 с позже, чем можно
                d.step(1 / 60.0, me, mine, foe, fire);
                fire.launch = false;
                if (n == 2 && d.missiles.size() == 2 && inc && std::fabs(length(inc->s.r - s.s.r) - 9000) < 50) apart = std::min(apart, length(d.missiles[0].s.r - d.missiles[1].s.r));
                for (auto& e : d.events) shot += e.side == 0 && e.kind == "shotdown";
                d.events.clear();
            }
            full[n] += shot == n;
        }
    std::printf("лазер отбил залп целиком, из 24: одна %d, две %d, три %d, четыре %d; в 9 км между ракетами не меньше %.0f м\n", full[1], full[2], full[3], full[4], apart);
    CHECK(full[1] >= 22 && full[2] >= 15 && full[3] <= 4 && full[4] == 0, "лазер и залп: %d %d %d %d", full[1], full[2], full[3], full[4]);
    CHECK(apart > 100, "ракеты залпа летят слишком близко: %g", apart);
    {   // Залп берёт по ракете из шахты, потом шахты перезаряжаются. Несовместимое оружие не ставится.
        const Loadout l = Loadout::make(0, {RAIL, PULSE, HEAVY, CANNON, MISSILE, ANTIRAD, MISSILE});
        CHECK(l.count[RAIL] == 1 && l.count[PULSE] == 1 && l.count[HEAVY] == 0 && l.count[CANNON] == 0 && l.count[MISSILE] == 1 && l.count[ANTIRAD] == 1, "места корпуса");
        Sim s(a.terrain);
        s.startCanyonApproach(-40000, 8000);
        Combat d(s, {}, 1, Loadout::make(2, {MISSILE, MISSILE, MISSILE, ANTIRAD}));
        Command fire;
        fire.launch = true;
        fire.salvo = 0;
        d.step(1 / 60.0, {}, fire, {}, {});
        CHECK(d.missiles.size() == 3 && d.f[0].loaded(MISSILE) == 0 && d.f[0].tubeWait(MISSILE) > 20, "залп из трёх шахт: %d", int(d.missiles.size()));
        d.step(1 / 60.0, {}, fire, {}, {});
        CHECK(d.missiles.size() == 3 && d.f[0].missiles(MISSILE) == 3 * (d.par.tubeLoad + HULLS[2].spare - 1), "до перезарядки пуска нет");
        fire.weapon = ANTIRAD;
        d.step(1 / 60.0, {}, fire, {}, {});
        CHECK(d.missiles.size() == 4 && d.missiles[3].antirad, "противорадарная из своей шахты");
        // Смена головок: весь запас становится другим видом, ракеты не теряются, шахты ждут.
        const int all = d.f[0].missiles(MISSILE) + d.f[0].missiles(ANTIRAD);
        d.reload(0, ANTIRAD);
        CHECK(d.f[0].missiles(ANTIRAD) == all && d.f[0].missiles(MISSILE) == 0 && d.f[0].tubesOf(ANTIRAD) == 4 && d.f[0].loaded(ANTIRAD) == 0,
              "смена ракет: было %d, стало %d", all, d.f[0].missiles(ANTIRAD));
    }
    // Противорадарная: по включённому радару попадает сквозь ловушки, выключенный радар и манёвр уводят её.
    auto antirad = [&](bool off) {
        int hits = 0;
        for (int k = 0; k < 12; ++k) {
            Sim s(a.terrain);
            s.startCanyonApproach(-40000, 8000);
            CombatParams p;
            p.seeSilent = 1e6;
            Combat d(s, p, uint32_t(k + 1), Loadout::make(2, {ANTIRAD}));
            d.enemy.s.r = normalize(s.s.r + normalize(s.s.v) * 25000) * length(s.s.r);
            d.enemy.s.v = s.s.v;
            Input foe;
            Command fire, his;
            fire.launch = true;
            fire.weapon = ANTIRAD;
            foe.hold = Hold::Up;
            while (d.t < 60 && (d.t < 1 || !d.missiles.empty())) {
                his.radar = !off || d.t < 5;
                his.decoy = d.t > 6;
                foe.throttle = off && d.t > 5 && d.t < 9 ? 1 : 0;
                d.step(1 / 60.0, {}, fire, foe, his);
                fire.launch = false;
                for (auto& e : d.events) hits += e.side == 1 && (e.kind == "debris" || e.kind == "direct");
                d.events.clear();
            }
        }
        return hits;
    };
    const int lit = antirad(false), dark = antirad(true);
    std::printf("противорадарная с 25 км, из 12: радар включён — %d, выключен и рывок — %d\n", lit, dark);
    CHECK(lit >= 11 && dark <= 1, "противорадарная: %d %d", lit, dark);
    // Импульсная пушка отключает управление; лазер греет и выгоняет из тишины.
    {
        auto duel = [&](int weapon, double range, double seconds, auto&& each) {
            Sim s(a.terrain);
            s.startCanyonApproach(-40000, 9000);
            CombatParams p;
            p.seeSilent = 1e6;
            Combat d(s, p, 3, Loadout::make(mountOf(weapon) == AXIAL ? 0 : 1, {weapon}));
            d.enemy.s.r = normalize(s.s.r + normalize(s.s.v) * range) * length(s.s.r);
            d.enemy.s.v = s.s.v;
            Input me, foe;
            Command fire, his;
            his.silent = true;
            fire.weapon = weapon;
            while (d.t < seconds && !d.over()) {
                me.hold = Hold::Face;
                me.face = d.aim(0, weapon);
                fire.fire = d.t > 2;
                if (d.f[1].stun > 0) foe.throttle = 1;
                d.step(1 / 60.0, me, fire, foe, his);
                each(d);
            }
        };
        double stunned = 0, moved = 0;
        duel(PULSE, 10000, 24, [&](Combat& d) { if (d.f[1].stun > 0) { stunned += 1 / 60.0; moved += d.f[1].throttle; } });
        CHECK(stunned > 15 && stunned < 17 && moved == 0, "оглушение: %g с, тяга %g", stunned, moved);
        // Оглушённого КАЗ не спасает, остальных спасает.
        for (int off = 0; off < 2; ++off) {
            Sim base(a.terrain);
            base.startCanyonApproach(-40000, 6000);
            Combat d(base, {}, 3, Loadout::make(0, {PULSE}), Loadout::make(0, {PULSE}));
            d.f[1].stun = off ? 5 : 0;
            Missile m;
            m.id = 1;
            m.owner = 0;
            m.age = 60;
            m.s = d.f[1].ship->s;
            const Vec3 side = normalize(m.s.r) * 1.0;
            m.s.r += side * 400;
            m.s.v += side * -1000;
            d.missiles.push_back(m);
            Input i0, i1;
            for (int k = 0; k < 60; ++k) d.step(1 / 60.0, i0, {}, i1, {});
            CHECK(d.f[1].alive == !off && d.f[1].kaz == CombatParams{}.kaz - !off, "КАЗ, оглушён %d: цел %d", off, int(d.f[1].alive));
        }
        double hull = 0;
        bool loud = false;
        duel(HEAVY, 10000, 30, [&](Combat& d) { hull = d.f[1].hull; loud |= d.f[1].overheated; });
        std::printf("импульсная пушка глушит на %.1f с; тяжёлый лазер с 10 км за 30 с снял %.2f корпуса, перегрел: %d\n", stunned, 1 - hull, loud);
        CHECK(hull < 0.85 && hull > 0.3, "тяжёлый лазер: %g", hull);
    }
    // Фишка должна работать: тихий режим у ботов с человеческой реакцией не должен явно вредить.
    // На 400 боях счёт ровный (191:197). При 60 боях разброс около 4 побед. Сравниваем стороны между собой: число ничьих зависит от урона.
    int with = 0, without = 0;
    for (int k = 0; k < 60; ++k) {
        Sim s(a.terrain);
        s.startCanyonApproach(-40000 + 1500 * (k % 9), 5000 + 400 * (k % 7));
        Combat d(s, {}, uint32_t(k + 1));
        Pilot p0(0), p1(1);
        p0.useSilent = false;
        p0.reaction = p1.reaction = 1.5;
        p0.skill = p1.skill = 0.4; // как противник в игре
        Command c0, c1;
        while (!d.over() && d.t < 900) {
            p0.control(d, 1 / 60.0, i0, c0);
            p1.control(d, 1 / 60.0, i1, c1);
            d.step(1 / 60.0, i0, c0, i1, c1);
        }
        without += d.winner == 0;
        with += d.winner == 1;
    }
    std::printf("дуэли: с тихим режимом %d побед, без него %d\n", with, without);
    CHECK(with + 4 >= without && with + without >= 12, "тихий режим вредит: %d против %d", with, without);
    // Уровни противника: опытный с тем же оружием должен уверенно бить новичка.
    int strong = 0;
    for (int k = 0; k < 12; ++k) {
        Sim s(a.terrain);
        s.startCanyonApproach(-40000 + 1500 * (k % 9), 5000 + 400 * (k % 7));
        const Preset& kit = presets()[3];
        const Loadout l = Loadout::make(kit.hull, kit.weapons);
        Pilot p[2] = {Pilot(0), Pilot(1)};
        for (int i = 0; i < 2; ++i) {
            p[i].setLevel(i == k % 2);
            p[i].adapt(l);
        }
        Combat d(s, {}, uint32_t(k + 1), l, l);
        Command c0, c1;
        while (!d.over() && d.t < 600) {
            p[0].control(d, 1 / 60.0, i0, c0);
            p[1].control(d, 1 / 60.0, i1, c1);
            d.step(1 / 60.0, i0, c0, i1, c1);
        }
        strong += d.winner == k % 2;
    }
    std::printf("опытный против новичка: %d побед из 12\n", strong);
    CHECK(strong >= 9, "опытный слабее новичка: %d из 12", strong);
    // Штурмовик должен уметь дойти до снайпера: быстрым рывком, не задерживаясь под рельсотроном.
    int reach = 0;
    for (int k = 0; k < 12; ++k) {
        Sim s(a.terrain);
        s.startCanyonApproach(-40000 + 1500 * (k % 9), 5000 + 400 * (k % 7));
        const Loadout l0 = Loadout::make(presets()[3].hull, presets()[3].weapons), l1 = Loadout::make(presets()[0].hull, presets()[0].weapons);
        Pilot p0(0), p1(1);
        p0.setLevel(2);
        p1.setLevel(1); // Ас ещё и сбивает разгон ракетами, до него доходят не всегда
        p0.adapt(l0);
        p1.adapt(l1);
        Combat d(s, {}, uint32_t(k + 1), l0, l1);
        Command c0, c1;
        bool in = false;
        while (!d.over() && d.t < 200 && !in) {
            p0.control(d, 1 / 60.0, i0, c0);
            p1.control(d, 1 / 60.0, i1, c1);
            d.step(1 / 60.0, i0, c0, i1, c1);
            in = length(s.s.r - d.enemy.s.r) < 4000;
        }
        reach += in;
    }
    std::printf("штурмовик дошёл до снайпера: %d из 12\n", reach);
    CHECK(reach >= 9, "штурмовик не доходит до снайпера: %d из 12", reach);
    // «Глушитель» с опытного уровня воюет как снайпер и глушит под готовый рельсотрон.
    for (int level = 0; level < 3; ++level) {
        Pilot p(0);
        p.setLevel(level);
        p.adapt(Loadout::make(presets()[1].hull, presets()[1].weapons));
        CHECK(p.finish == (level > 0) && p.saveRockets == (level > 0), "«Глушитель», уровень %d: не бережёт ракеты для оглушённого", level);
        CHECK(p.usePulse == (level > 0) && (p.keep > 0) == (level > 0) && (p.combo > 0) == (level > 0), "«Глушитель», уровень %d: связка %d, отход %g", level, int(p.usePulse), p.keep);
    }
    // Снайпер и «Глушитель» держат выгодную дистанцию, а не висят далеко: раньше половина их боёв кончалась ничьей.
    {
        double apart = 0, n = 0;
        int ended = 0;
        for (int k = 0; k < 8; ++k) {
            Sim s(a.terrain);
            s.startCanyonApproach(-44000 + 2500 * k, 4200 + 400 * k);
            const Loadout l0 = Loadout::make(presets()[1].hull, presets()[1].weapons), l1 = Loadout::make(presets()[0].hull, presets()[0].weapons);
            Pilot p0(0), p1(1);
            p0.setLevel(2);
            p1.setLevel(2);
            p0.adapt(l0);
            p1.adapt(l1);
            CHECK(p0.hold > 0 && p0.hold < p1.hold, "«Глушителю» нужно ближе, чем снайперу: %g и %g", p0.hold, p1.hold);
            Combat d(s, {}, uint32_t(k + 1), l0, l1);
            Input i0, i1;
            Command c0, c1;
            while (!d.over() && d.t < 400) {
                p0.control(d, 1 / 60.0, i0, c0);
                p1.control(d, 1 / 60.0, i1, c1);
                d.step(1 / 60.0, i0, c0, i1, c1);
                if (d.t > 60) apart += length(d.enemy.s.r - s.s.r), ++n;
            }
            ended += d.over();
        }
        std::printf("«Глушитель» — снайпер: дистанция %.0f км, закончено боёв %d из 8\n", apart / std::max(1.0, n) / 1000, ended);
        CHECK(n == 0 || apart / n < 32000, "дистанцию не держат: %g", apart / n);
        CHECK(ended >= 6, "бои не заканчиваются: %d из 8", ended);
    }
    // Снайпер подсвечивает радаром того, кто крадётся без тяги, и потому стреляет чаще, чем вслепую.
    int flashes[2] = {};
    for (int k = 0; k < 24; ++k) {
        Sim s(a.terrain);
        s.startCanyonApproach(-44000 + 1500 * (k / 2), 4200 + 300 * (k / 2));
        const Loadout l0 = Loadout::make(presets()[1].hull, presets()[1].weapons), l1 = Loadout::make(presets()[0].hull, presets()[0].weapons);
        Pilot p0(0), p1(1);
        p0.setLevel(2);
        p1.setLevel(2);
        p0.adapt(l0);
        p1.adapt(l1);
        p0.sneak(l0);
        CHECK(p1.gunRadar > 0 && p0.gunRadar == 0, "подсветка для рельсотрона не у того: %g и %g", p1.gunRadar, p0.gunRadar);
        if (k % 2) p1.gunRadar = 0;
        Combat d(s, {}, uint32_t(k / 2 + 1), l0, l1);
        Input i0, i1;
        Command c0, c1;
        const int full = d.f[1].slugs;
        while (!d.over() && d.t < 60) {
            p0.control(d, 1 / 60.0, i0, c0);
            p1.control(d, 1 / 60.0, i1, c1);
            d.step(1 / 60.0, i0, c0, i1, c1);
        }
        flashes[k % 2] += full - d.f[1].slugs;
    }
    std::printf("выстрелов снайпера по крадущемуся за минуту: %.1f, без подсветки радаром %.1f\n", flashes[0] / 12.0, flashes[1] / 12.0);
    CHECK(flashes[0] > flashes[1] * 1.15, "подсветка не помогает снайперу стрелять: %d против %d", flashes[0], flashes[1]);
    // К снайперу умеют подойти и «Прожигатель», и штурмовик, который крадётся в тишине.
    for (int kit : {2, 3}) {
        int won = 0;
        double hush = 0;
        for (int k = 0; k < 24; ++k) {
            Sim s(a.terrain);
            s.startCanyonApproach(-44000 + 1500 * (k / 2), 4200 + 300 * (k / 2));
            Loadout l[2];
            Pilot p[2] = {Pilot(0), Pilot(1)};
            for (int i = 0; i < 2; ++i) {
                const Preset& x = presets()[i == k % 2 ? size_t(kit) : 0];
                l[i] = Loadout::make(x.hull, x.weapons);
                p[i].setLevel(1);
                p[i].adapt(l[i]);
                if (i == k % 2 && kit == 3) p[i].sneak(l[i]);
            }
            Combat d(s, {}, uint32_t(k + 1), l[0], l[1]);
            double quiet = 0;
            Input i0, i1;
            Command c0, c1;
            while (!d.over() && d.t < 300) {
                p[0].control(d, 1 / 60.0, i0, c0);
                p[1].control(d, 1 / 60.0, i1, c1);
                d.step(1 / 60.0, i0, c0, i1, c1);
                quiet += d.f[k % 2].silent;
            }
            hush += quiet / (d.t * 60) / 24;
            won += d.winner == k % 2;
        }
        std::printf("%s против снайпера: %d из 24\n", presets()[size_t(kit)].name, won);
        CHECK(kit != 3 || hush > 0.25, "тихий подход не тихий: %g", hush);
        CHECK(won >= 3, "%s снова проигрывает снайперу: %d из 24", presets()[size_t(kit)].name, won);
    }
    // И снайпер не должен быть беззащитен: отходит и стреляет, пока штурмовик сближается.
    // Проверяем опытных: Ас-штурмовик намеренно сильнее, он ещё и тормозит снайпера ракетами по одной.
    int held = 0;
    for (int k = 0; k < 16; ++k) {
        Sim s(a.terrain);
        s.startCanyonApproach(-40000 + 1500 * (k % 9), 5000 + 400 * (k % 7));
        const Loadout l0 = Loadout::make(presets()[3].hull, presets()[3].weapons), l1 = Loadout::make(presets()[0].hull, presets()[0].weapons);
        Pilot p0(0), p1(1);
        p0.setLevel(1);
        p1.setLevel(1);
        p0.adapt(l0);
        p1.adapt(l1);
        Combat d(s, {}, uint32_t(k + 1), l0, l1);
        Command c0, c1;
        while (!d.over() && d.t < 400) {
            p0.control(d, 1 / 60.0, i0, c0);
            p1.control(d, 1 / 60.0, i1, c1);
            d.step(1 / 60.0, i0, c0, i1, c1);
        }
        held += d.winner == 1;
    }
    std::printf("снайпер отбился от штурмовика: %d из 16\n", held);
    CHECK(held >= 3, "снайпер беззащитен против штурмовика: %d из 16", held);
    // Ракеты опасны новичку, а опытного только отвлекают: от залпа он уходит, но тратит на это ход.
    for (int level = 0; level < 3; ++level) {
        int fired = 0, came = 0;
        double moved = 0;
        for (int k = 0; k < 24; ++k) {
            Sim s(a.terrain);
            s.startCanyonApproach(-45000 + 800 * k, 5000 + 150 * k);
            const Loadout l0 = Loadout::make(presets()[4].hull, presets()[4].weapons), l1 = Loadout::make(presets()[0].hull, presets()[0].weapons);
            Combat d(s, {}, uint32_t(k + 1), l0, l1);
            d.enemy.s.r = normalize(s.s.r + normalize(d.enemy.s.r - s.s.r) * 25000) * length(d.enemy.s.r);
            d.enemy.s.v = s.s.v;
            for (auto& x : d.f[1].tubes) x.full = false;
            d.f[1].stock[MISSILE] = d.f[1].slugs = 0;
            Pilot p1(1);
            p1.setLevel(level);
            p1.adapt(l1);
            Input i1;
            Command c1;
            const int had = d.f[0].missiles(MISSILE);
            while (!d.over() && d.t < 45) {
                Command c0;
                c0.radar = true;
                c0.launch = d.t > 3 && d.t < 3.5;
                c0.weapon = MISSILE;
                c0.salvo = 0;
                p1.control(d, 1 / 60.0, i1, c1);
                d.step(1 / 60.0, {}, c0, i1, c1);
            }
            fired += had - d.f[0].missiles(MISSILE);
            for (auto& e : d.events) came += e.side == 1 && (e.kind == "debris" || e.kind == "direct");
            moved += length(d.enemy.s.v - s.s.v) / 24;
        }
        std::printf("залп ракетчика, уровень %d: дошло %d из %d, цель набрала %.0f м/с\n", level, came, fired, moved);
        CHECK(fired >= 90, "залпа не было: %d", fired);
        CHECK(level ? came < fired * 0.4 : came > fired * 0.45, "уровень %d: дошло %d ракет из %d", level, came, fired);
        CHECK(!level || moved > 200, "ракеты не отвлекают: %g м/с", moved);
    }
    // Между уклонениями стреляют все, у кого есть чем, кроме новичков.
    for (int level = 0; level < 3; ++level) {
        Pilot sniper(0), stormer(0);
        sniper.setLevel(level);
        stormer.setLevel(level);
        sniper.adapt(Loadout::make(presets()[0].hull, presets()[0].weapons));
        stormer.adapt(Loadout::make(presets()[3].hull, presets()[3].weapons));
        CHECK((sniper.returnFire > 0) == (level > 0) && (stormer.cannonFire > 0) == (level > 0) && stormer.launchUnder == (level > 0), "уровень %d: отстрел между уклонениями не у того", level);
    }
    // Обстрел ракетами издалека не должен быть беспроигрышным: снайпер идёт на сближение.
    {
        int won = 0;
        for (int k = 0; k < 24; ++k) {
            Sim s(a.terrain);
            s.startCanyonApproach(-45000 + 20000 * std::fmod(k * 0.618034, 1.0), 4000 + 4000 * std::fmod(k * 0.414214, 1.0));
            const Loadout l0 = Loadout::make(presets()[4].hull, presets()[4].weapons), l1 = Loadout::make(presets()[0].hull, presets()[0].weapons);
            Pilot p0(0), p1(1);
            p0.setLevel(2);
            p1.setLevel(2);
            p0.adapt(l0);
            p1.adapt(l1);
            p0.hold = 32000;
            p0.launchRange = p0.fleeRange = 45000;
            Combat d(s, {}, uint32_t(k + 1), l0, l1);
            Input i0, i1;
            Command c0, c1;
            while (!d.over() && d.t < 400) {
                p0.control(d, 1 / 60.0, i0, c0);
                p1.control(d, 1 / 60.0, i1, c1);
                d.step(1 / 60.0, i0, c0, i1, c1);
            }
            won += d.winner == 1;
        }
        std::printf("снайпер против обстрела с 32 км: %d из 24\n", won);
        CHECK(won >= 5, "дальний обстрел снова беспроигрышный: %d из 24", won);
    }
    // Снайпер и штурмовик примерно равны, ракетчик слабее: его ракеты не должны решать бой издалека. Старты случайные: на нескольких постоянных счёт зависит от удачи.
    for (int level : {1, 2})
        for (auto [x, y] : {std::pair<int, int>{4, 3}, {4, 0}, {0, 3}}) {
            int won = 0, lost = 0;
            for (int k = 0; k < 24; ++k) {
                Sim s(a.terrain);
                const double u = std::fmod(k * 0.618034, 1.0), w = std::fmod(k * 0.414214, 1.0);
                s.startCanyonApproach(-45000 + 20000 * u, 4000 + 4000 * w);
                const Loadout l0 = Loadout::make(presets()[size_t(x)].hull, presets()[size_t(x)].weapons), l1 = Loadout::make(presets()[size_t(y)].hull, presets()[size_t(y)].weapons);
                const bool swap = k % 2;
                Pilot p0(0), p1(1);
                p0.setLevel(level);
                p1.setLevel(level);
                p0.adapt(swap ? l1 : l0);
                p1.adapt(swap ? l0 : l1);
                Combat d(s, {}, uint32_t(k + 1), swap ? l1 : l0, swap ? l0 : l1);
                Command c0, c1;
                while (!d.over() && d.t < 400) {
                    p0.control(d, 1 / 60.0, i0, c0);
                    p1.control(d, 1 / 60.0, i1, c1);
                    d.step(1 / 60.0, i0, c0, i1, c1);
                }
                won += d.winner == (swap ? 1 : 0);
                lost += d.winner == (swap ? 0 : 1);
            }
            std::printf("равновесие, уровень %d: %s — %s %d : %d\n", level, presets()[size_t(x)].name, presets()[size_t(y)].name, won, lost);
            CHECK(x == 4 ? won < lost : won >= 4 && lost >= 4, "соотношение классов нарушено: %d против %d", won, lost);
        }
    // Снаряд рельсотрона прошивает броню, снаряд автопушки она ослабляет.
    double loss[2][2] = {};
    for (int hull = 0; hull < 2; ++hull)
        for (int k = 0; k < 40; ++k) {
            Sim s(a.terrain);
            s.startCanyonApproach(-40000, 5000);
            Combat d(s, {}, uint32_t(k + 1), Loadout::make(0, {RAIL}), Loadout::make(hull, {MISSILE}));
            Slug g;
            g.weapon = k % 2 ? CANNON : RAIL;
            g.s = d.enemy.s;
            g.s.r += normalize(g.s.r) * 50;
            g.s.v += normalize(g.s.r) * -6000;
            d.slugs.push_back(g);
            Command c0, c1;
            Input n0, n1;
            for (int j = 0; j < 6; ++j) d.step(1 / 60.0, n0, c0, n1, c1);
            loss[hull][k % 2] += (1 - d.f[1].hull) / 20;
        }
    std::printf("урон: рельсотрон %.3f и по броне %.3f, автопушка %.4f и по броне %.4f\n", loss[0][0], loss[1][0], loss[0][1], loss[1][1]);
    CHECK(loss[0][0] > 0.15 && std::fabs(loss[1][0] / loss[0][0] - 1) < 0.1, "броня держит рельсотрон: %.3f против %.3f", loss[1][0], loss[0][0]);
    CHECK(loss[1][1] > 0 && loss[1][1] < loss[0][1] * 0.75, "броня не держит автопушку: %.4f против %.4f", loss[1][1], loss[0][1]);
    // Ас-снайпер отстреливается под ракетами, а не только убегает.
    int shots[2] = {};
    for (int k = 0; k < 24; ++k) {
        Sim s(a.terrain);
        s.startCanyonApproach(-40000 + 1500 * (k / 2 % 9), 5000 + 400 * (k / 2 % 7));
        const Loadout l0 = Loadout::make(presets()[3].hull, presets()[3].weapons), l1 = Loadout::make(presets()[0].hull, presets()[0].weapons);
        Pilot p0(0), p1(1);
        p0.setLevel(2);
        p1.setLevel(2);
        p0.adapt(l0);
        p1.adapt(l1);
        p1.launchRange = p1.fleeRange = 0; // сравниваем только стрельбу, без своих ракет
        if (k % 2 == 0) p1.returnFire = 0, p1.stand = false;
        Combat d(s, {}, uint32_t(k / 2 + 1), l0, l1);
        Command c0, c1;
        while (!d.over() && d.t < 200) {
            p0.control(d, 1 / 60.0, i0, c0);
            p1.control(d, 1 / 60.0, i1, c1);
            d.step(1 / 60.0, i0, c0, i1, c1);
        }
        shots[k % 2] += 20 - d.f[1].slugs;
    }
    std::printf("выстрелов снайпера: без навыка %d, с навыком %d\n", shots[0], shots[1]);
    CHECK(shots[1] > shots[0] * 1.15, "Ас-снайпер не отстреливается: %d против %d", shots[1], shots[0]);
}

int main() {
    testOrbits();
    testRocket();
    testWarpEqualsRealtime();
    testSoi();
    testTerrain();
    testPatches();
    testLanding();
    testHold();
    testBot();
    testCombat();
    std::puts(fails ? "ЕСТЬ ОШИБКИ" : "все тесты прошли");
    return fails != 0;
}
