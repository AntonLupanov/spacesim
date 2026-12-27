#include "space_sim.h"

#include <chrono>
#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;
using sim::Vec3;

static Vector3 gv(const Vec3& v) { return Vector3(real_t(v.x), real_t(v.y), real_t(v.z)); }
static Vec3 sv(const Vector3& v) { return {v.x, v.y, v.z}; }

static constexpr int MAX_LEVEL = 12;        // клетка около 2 м, точка карты нормалей 0,8 м
static constexpr double UPLOAD_BUDGET_MS = 2.5; // не больше стольких мс кадра на загрузку участков
static constexpr double PREFETCH = 1.25;    // во столько раз дальше границы перехода начинаем строить участок
static constexpr double FADE_SECONDS = 0.6;
static constexpr double REBASE = 3000;      // м от начала координат, после которых переносим его к кораблю
static constexpr double ROCK_RANGE = 850;   // дальше камни не видны, см. rock.gdshader

SpaceSim::SpaceSim() {
    unsigned n = std::thread::hardware_concurrency();
    n = n > 3 ? std::min(n - 2, 6u) : 1;
    for (unsigned i = 0; i < n; ++i) workers.emplace_back([this] { worker(); });
}
SpaceSim::~SpaceSim() {
    {
        std::lock_guard<std::mutex> l(mtx);
        stop = true;
    }
    cv.notify_all();
    for (auto& w : workers) w.join();
}

void SpaceSim::configure(const Dictionary& c) {
    sim::ShipParams& p = world.ship;
    auto get = [&](const char* k, double& v) { if (c.has(k)) v = double(c[k]); };
    get("dry_mass", p.dryMass);
    get("propellant", p.propellant);
    get("exhaust_velocity", p.exhaust);
    get("main_accel_g", p.maxAccelG);
    get("rcs_accel_g", p.rcsAccelG);
    get("max_turn_rate", p.maxRate);
    get("turn_accel", p.angAccel);
    get("land_max_vertical", p.landMaxV);
    get("land_max_horizontal", p.landMaxH);
    world.propellant = p.propellant;
}

void SpaceSim::set_controls(const Vector3& stick, const Vector3& rcs, double throttle, bool damp, int hold, bool surf) {
    input.stick = sv(stick);
    input.rcs = sv(rcs);
    input.throttle = throttle;
    input.damp = damp;
    hold_mode = hold;
    input.hold = sim::Hold(std::min(hold, 4));
    input.surfaceFrame = surf;
}

static const char* WEAPON_NAMES[sim::WEAPONS] = {"Рельсотрон", "Лазер", "Автопушка", "Ракеты", "Импульсная пушка", "Тяжёлый лазер", "Противорадарные"};

Dictionary SpaceSim::catalog() const {
    Array hulls, weapons, sets;
    for (const auto& h : sim::HULLS) {
        Array slots;
        for (int n : h.slots) slots.push_back(n);
        Dictionary x;
        x["name"] = String::utf8(h.name);
        x["slots"] = slots;
        hulls.push_back(x);
    }
    for (int w = 0; w < sim::WEAPONS; ++w) {
        Dictionary x;
        x["name"] = String::utf8(WEAPON_NAMES[w]);
        x["mount"] = sim::mountOf(w);
        weapons.push_back(x);
    }
    for (const auto& p : sim::presets()) {
        Array list;
        for (int w : p.weapons) list.push_back(w);
        Dictionary x;
        x["name"] = String::utf8(p.name);
        x["note"] = String::utf8(p.note);
        x["hull"] = p.hull;
        x["weapons"] = list;
        sets.push_back(x);
    }
    Dictionary d;
    d["hulls"] = hulls;
    d["weapons"] = weapons;
    d["presets"] = sets;
    return d;
}

void SpaceSim::combat_start(const Dictionary& c, int seed, const Dictionary& mine, const Dictionary& his) {
    sim::CombatParams p;
    auto num = [&](const char* k, double& v) { if (c.has(k)) v = double(c[k]); };
    auto cnt = [&](const char* k, int& v) { if (c.has(k)) v = int(c[k]); };
    num("see_engine", p.seeEngine);
    num("see_idle", p.seeIdle);
    num("see_silent", p.seeSilent);
    num("see_radar", p.seeRadar);
    num("radar_range", p.radarRange);
    num("silent_time", p.silentTime);
    num("cool_time", p.coolTime);
    num("cold_gas_g", p.coldGasG);
    num("missile_accel_g", p.missileAccelG);
    num("missile_delta_v", p.missileDv);
    num("missile_spread", p.missileSpread);
    num("missile_blind", p.missileBlind);
    num("engine_loss", p.engineLoss);
    num("missile_closing", p.missileClosing);
    num("seeker_engine", p.seekerEngine);
    num("seeker_idle", p.seekerIdle);
    num("seeker_silent", p.seekerSilent);
    num("cold_gas_dv", p.coldGasDv);
    num("cold_gas_refill", p.coldGasRefill);
    num("decoy_reload", p.decoyReload);
    num("slug_speed", p.slugSpeed);
    num("slug_range", p.slugRange);
    num("slug_reload", p.slugReload);
    num("slug_scatter", p.slugScatter);
    num("slug_damage", p.slugDamage);
    num("slug_missile_hit", p.slugMissileHit);
    num("slug_heat", p.slugHeat);
    num("laser_range", p.laserRange);
    num("laser_kill", p.laserKill);
    num("laser_hull", p.laserHull);
    num("laser_near", p.laserNear);
    num("laser_alert", p.laserAlert);
    num("heavy_near", p.heavyNear);
    num("heavy_missile", p.heavyMissile);
    num("heavy_kill", p.heavyKill);
    num("heavy_lock", p.heavyLock);
    num("heavy_shot", p.heavyShot);
    num("laser_time", p.laserTime);
    num("laser_charge", p.laserCharge);
    num("laser_cone", p.laserCone);
    num("laser_heat", p.laserHeat);
    cnt("shells", p.rounds);
    num("shell_speed", p.shellSpeed);
    num("shell_range", p.shellRange);
    num("shell_rate", p.shellRate);
    num("shell_scatter", p.shellScatter);
    num("shell_damage", p.shellDamage);
    num("shell_missile_hit", p.shellMissileHit);
    num("shell_heat", p.shellHeat);
    cnt("slugs", p.slugs);
    num("kaz_range", p.kazRange);
    num("debris", p.debris);
    num("decoy_time", p.decoyTime);
    num("decoy_coast", p.decoyCoast);
    num("decoy_thrust", p.decoyThrust);
    num("decoy_regain", p.decoyRegain);
    cnt("tube_load", p.tubeLoad);
    num("tube_reload", p.tubeReload);
    num("tube_swap", p.tubeSwap);
    num("salvo_spread", p.salvoSpread);
    cnt("enemy_decoys", p.foeDecoys);
    num("laser_warm", p.laserWarm);
    num("heavy_range", p.heavyRange);
    num("heavy_hull", p.heavyHull);
    num("heavy_warm", p.heavyWarm);
    num("heavy_time", p.heavyTime);
    num("heavy_charge", p.heavyCharge);
    num("heavy_heat", p.heavyHeat);
    cnt("pulses", p.pulses);
    num("pulse_speed", p.pulseSpeed);
    num("pulse_range", p.pulseRange);
    num("pulse_reload", p.pulseReload);
    num("pulse_hit", p.pulseHit);
    num("pulse_stun", p.pulseStun);
    num("pulse_damage", p.pulseDamage);
    if (c.has("pulse_kaz")) p.pulseKaz = bool(c["pulse_kaz"]);
    num("pulse_heat", p.pulseHeat);
    cnt("decoys", p.decoys);
    cnt("kaz", p.kaz);
    auto kit = [](const Dictionary& d) {
        std::vector<int> w;
        const Array a = d.get("weapons", Array());
        for (int i = 0; i < a.size(); ++i) w.push_back(int(a[i]));
        return sim::Loadout::make(int(d.get("hull", 0)), w);
    };
    const sim::Loadout own = kit(mine), foe = kit(his);
    const int level = std::max(0, std::min(int(his.get("level", 1)), 2));
    if (p.foeDecoys < 0) p.foeDecoys = 4 + 2 * level;
    fight = std::make_unique<sim::Combat>(world, p, uint32_t(seed), own, foe);
    foe_pilot = sim::Pilot(1);
    my_pilot = sim::Pilot(0);
    foe_pilot.setLevel(level);
    num("enemy_reaction", foe_pilot.reaction);
    my_pilot.adapt(own);
    foe_pilot.adapt(foe); // стиль боя по оружию; числа ниже, если они есть в файле, важнее
    if (bool(his.get("sneak", false))) foe_pilot.sneak(foe);
    num("enemy_gun_every", foe_pilot.gunEvery);
    num("enemy_launch_every", foe_pilot.launchEvery);
    num("enemy_salvo_skill", foe_pilot.salvoSkill);
    num("enemy_laser", foe_pilot.laserUse);
    num("enemy_weave", foe_pilot.weave);
    num("enemy_gun_range", foe_pilot.gunRange);
    num("enemy_cannon_range", foe_pilot.cannonRange);
    cnt("enemy_salvo", foe_pilot.salvo);
    num("enemy_skill", foe_pilot.skill);
    num("enemy_standoff", foe_pilot.standoff);
    num("enemy_throttle", foe_pilot.gentle);
    order = {};
}
void SpaceSim::combat_command(bool launch, bool decoy, bool silent, bool radar, bool fire, int weapon, bool at_missile, int salvo) {
    order.fire = fire && !sim::isMissile(weapon);
    order.salvo = salvo;
    order.weapon = weapon;
    order.atMissile = at_missile;
    order.launch |= launch;
    order.decoy |= decoy;
    order.silent = silent;
    order.radar = radar;
}
void SpaceSim::combat_reload(int type) { order.load = type; }
Dictionary SpaceSim::combat_state() {
    Dictionary d;
    if (!fight) return d;
    const sim::Combat& c = *fight;
    const auto& b = world.cur();
    auto at = [&](const Vec3& r) { return gv(b.toFixed(r - world.s.r, world.t)); }; // относительно корабля, как всё в сцене
    const sim::Fighter &me = c.f[0], &foe = c.f[1];
    d["time"] = c.t;
    d["winner"] = c.winner;
    d["heat"] = me.heat;
    d["throttle"] = me.throttle;
    d["silent"] = me.silent;
    d["overheated"] = me.overheated;
    d["radar"] = me.radar;
    d["hull"] = me.hull;
    d["signature"] = me.signature;
    Array arms; // установленное оружие по порядку клавиш: осевое, курсовое, ракеты
    for (int w : {sim::PULSE, sim::RAIL, sim::HEAVY, sim::LASER, sim::CANNON, sim::MISSILE, sim::ANTIRAD}) {
        const bool rocket = sim::isMissile(w);
        if (!me.load.count[w] && !(rocket && me.missiles(w))) continue;
        const bool beam = w == sim::LASER || w == sim::HEAVY;
        Dictionary x;
        x["weapon"] = w;
        x["name"] = String::utf8(WEAPON_NAMES[w]);
        x["count"] = rocket ? me.tubesOf(w) : me.load.count[w];
        x["left"] = me.ammo(w);
        x["loaded"] = rocket ? me.loaded(w) : 0;
        x["wait"] = rocket ? me.tubeWait(w) : beam || w == sim::CANNON ? 0.0 : me.gunWait(w);
        if (rocket) { // по шахтам: 0 — готова, больше нуля — секунды зарядки, -1 — пуста
            Array tubes;
            for (const sim::Tube& t : me.tubes)
                if (t.type == w) tubes.push_back(t.full ? t.wait : -1.0);
            x["tubes"] = tubes;
        }
        x["charge"] = beam ? (w == sim::HEAVY ? me.heavyCharge : me.charge) : -1.0;
        x["drained"] = w == sim::HEAVY ? me.heavyDrained : w == sim::LASER && me.drained;
        arms.push_back(x);
    }
    d["arms"] = arms;
    d["stun"] = me.stun;
    d["foe_stun"] = me.track.live ? foe.stun : 0.0;
    d["has_laser"] = me.load.count[sim::LASER] > 0;
    d["decoys_left"] = me.decoys;
    d["kaz"] = me.kaz;
    d["decoy_wait"] = me.decoyWait;
    d["cold_gas"] = c.par.coldGasDv > 0 ? std::max(0.0, me.coldGas) / c.par.coldGasDv : 0.0;
    d["charge"] = me.charge;
    d["drained"] = me.drained;
    // Что противник знает о нас. seen: 0 — не видит, 1 — видит сам, 2 — видит радаром.
    d["painted"] = me.painted;
    d["seen"] = foe.track.live ? (foe.track.byRadar ? 2 : 1) : 0;
    d["seen_age"] = c.t - foe.track.seen;
    d["seen_off"] = sim::length(c.predicted(1).r - world.s.r); // насколько его расчёт расходится с нашим местом
    d["seeker_silent"] = c.par.seekerSilent;
    const Vec3 lead = c.aim(0, order.weapon, order.atMissile);
    d["aim"] = gv(b.toFixed(lead, world.t));
    const sim::Missile* inc = c.incoming(0);
    const bool at_inc = c.shotAt(0, order.weapon, order.atMissile) != nullptr;
    d["aim_missile"] = at_inc;
    d["incoming"] = inc != nullptr;
    d["aim_heat"] = inc ? inc->heat : 0.0;
    d["aim_dist"] = sim::length((at_inc ? inc->s.r : c.predicted(0).r) - world.s.r);
    d["aim_ok"] = !sim::isMissile(order.weapon) && c.inCone(0, order.weapon, order.atMissile);
    d["aim_lock"] = std::min(1.0, me.lock / c.par.heavyLock); // тяжёлый лазер ведёт ракету
    d["spot"] = c.spot(order.weapon, sim::length(c.predicted(0).r - world.s.r)); // доля урона лазера на этой дальности
    d["gun_range"] = c.range(order.weapon);
    d["under_fire"] = c.underFire(0);
    PackedVector3Array shots, shells, pulses; // пары точек: снаряд и хвост следа
    for (const auto& g : c.slugs) {
        if (g.weapon == sim::CANNON) {
            shells.push_back(at(g.s.r));
            shells.push_back(at(g.s.r - (g.s.v - world.s.v) * std::min(g.age, 0.03)));
            continue;
        }
        PackedVector3Array& to = g.weapon == sim::PULSE ? pulses : shots;
        to.push_back(at(g.s.r));
        to.push_back(at(g.s.r - (g.s.v - world.s.v) * std::min(g.age, 0.06)));
    }
    d["slugs"] = shots;
    d["shells"] = shells;
    d["pulses"] = pulses;
    PackedVector3Array beams; // пары точек: наш луч, луч противника; нет луча — нет и пары
    for (int i = 0; i < 2; ++i)
        if (c.f[i].beam) {
            beams.push_back(at(c.f[i].ship->s.r));
            beams.push_back(at(c.f[i].beamTo));
        }
    d["beams"] = beams;
    d["my_beam"] = me.beam;
    PackedFloat32Array dmg;
    for (double x : me.damage) dmg.push_back(float(x));
    d["damage"] = dmg;
    const sim::Track& k = me.track;
    const sim::State p = c.predicted(0);
    const Vec3 to = p.r - world.s.r;
    d["foe_pos"] = at(p.r);
    d["foe_live"] = k.live;
    d["foe_age"] = c.t - k.seen;
    d["foe_error"] = k.error;
    d["foe_burning"] = k.burning;
    d["foe_closing"] = -sim::dot(p.v - world.s.v, sim::normalize(to));
    PackedVector3Array path;
    for (int i = 0; i <= 24; ++i) path.push_back(gv(b.toFixed(sim::propagate(b.mu, p, i * 4.0).r, world.t + i * 4.0) - b.toFixed(world.s.r, world.t)));
    d["foe_path"] = path;
    // Настоящее место корабля: рисуем его, только пока цель видна или совсем рядом.
    const double dist = sim::length(c.enemy.s.r - world.s.r);
    d["foe_visible"] = foe.alive && c.enemy.body == world.body && (k.live || dist < 15000);
    d["foe_true"] = at(c.enemy.s.r);
    auto ax = [&](Vec3 a) { return gv(b.toFixed(c.enemy.q.rotate(a), world.t)); };
    Basis fb;
    fb.set_column(0, ax({1, 0, 0}));
    fb.set_column(1, ax({0, 1, 0}));
    fb.set_column(2, ax({0, 0, 1}));
    d["foe_basis"] = fb.orthonormalized();
    d["foe_throttle"] = k.live ? foe.throttle : 0.0;
    Array ms;
    for (const auto& m : c.missiles) {
        if (!m.seen[0]) continue;
        Dictionary x;
        x["pos"] = at(m.s.r);
        x["mine"] = m.owner == 0;
        x["burning"] = m.burning;
        x["antirad"] = m.antirad;
        const Vec3 r = (m.owner == 0 ? p.r : world.s.r) - m.s.r, v = (m.owner == 0 ? p.v : world.s.v) - m.s.v;
        const double cl = -sim::dot(v, sim::normalize(r));
        x["fooled"] = m.owner == 1 && m.decoy >= 0;
        x["tgo"] = cl > 50 ? sim::length(r) / cl : -1.0;
        ms.push_back(x);
    }
    d["missiles"] = ms;
    Array ds;
    for (const auto& x : c.decoys) ds.push_back(at(x.s.r));
    d["decoys"] = ds;
    Array ev;
    for (const auto& e : fight->events) {
        // Чужие дела игрок узнаёт, только если видит противника.
        if (e.side == 1 && !(k.live || e.kind == "debris" || e.kind == "direct" || e.kind == "destroyed" || e.kind == "crash" || e.kind == "decoyed" || e.kind == "slug" || e.kind == "shell" || e.kind == "gun" || e.kind == "pulse_gun" || e.kind == "stunned" || e.kind == "shotdown" || e.kind == "miss")) continue;
        Dictionary x;
        x["side"] = e.side;
        x["kind"] = String::utf8(e.kind.c_str());
        x["value"] = e.value;
        x["pos"] = at(e.pos);
        ev.push_back(x);
    }
    fight->events.clear();
    d["events"] = ev;
    return d;
}

sim::Vec3 SpaceSim::fight_nose() {
    const sim::State foe = fight->predicted(0);
    const Vec3 to = foe.r - world.s.r;
    if (hold_mode == 6) {
        const Vec3 rel = foe.v - world.s.v;
        return sim::length(rel) > 5 ? rel : to;
    }
    if (hold_mode == 5) {
        const sim::Missile* m = nullptr;
        for (const auto& x : fight->missiles)
            if (x.owner == 1 && x.seen[0] && x.decoy < 0 && x.closing > 50 && (!m || x.tgo < m->tgo)) m = &x;
        const Vec3 l = sim::normalize(m ? world.s.r - m->s.r : -to), up = sim::normalize(world.s.r);
        // Ближайшее к нынешнему носу направление поперёк; скорость не наращиваем, у земли уходим вверх.
        Vec3 n = world.forward() - (world.s.v - foe.v) * 0.001 + up * (world.clearance() < 2500 ? 1.5 : 0.1);
        n = n - l * sim::dot(n, l);
        if (sim::length(n) < 0.05) n = sim::cross(l, up);
        return sim::normalize(n);
    }
    const double range = sim::isMissile(order.weapon) ? 0 : fight->range(order.weapon);
    return fight->shotAt(0, order.weapon, order.atMissile) || sim::length(to) < range ? fight->aim(0, order.weapon, order.atMissile) : to; // вблизи сразу в точку упреждения
}

double SpaceSim::advance(double dt, double warp) {
    double left = 0;
    if (fight) {
        warp = std::min({warp, fight->maxWarp(), world.maxWarp(input), 10.0});
        left = dt * warp;
        while (left > 1e-9) {
            const double h = std::min(left, 1.0 / 60);
            sim::Input mine = input, theirs;
            sim::Command cm = order, ct;
            if (bot_on) my_pilot.control(*fight, h, mine, cm);
            else if (input.hold == sim::Hold::Face) mine.face = fight_nose();
            foe_pilot.control(*fight, h, theirs, ct);
            fight->step(h, mine, cm, theirs, ct);
            order.launch = order.decoy = false;
            order.load = -1;
            left -= h;
        }
        return warp;
    }
    if (bot_on) {
        warp = std::min(warp, 50.0);
        left = dt * warp;
        while (left > 1e-9) {
            double h = std::min(left, 1.0 / 30);
            world.step(h, bot.control(world));
            left -= h;
        }
        return warp;
    }
    warp = std::min(warp, world.maxWarp(input));
    world.step(dt * warp, input);
    return warp;
}
void SpaceSim::reset_canyon(double s, double alt) { world.startCanyonApproach(s, alt); }

Dictionary SpaceSim::telemetry() const {
    Dictionary d;
    const auto& b = world.cur();
    const Vec3 up = sim::normalize(world.s.r), sv_ = world.surfVel();
    const double vv = sim::dot(sv_, up);
    const auto o = sim::orbitInfo(b.mu, world.s);
    d["time"] = world.t;
    d["body"] = String::utf8(b.name.c_str());
    d["status"] = int(world.status);
    d["altitude"] = world.altitude();
    d["clearance"] = world.clearance();
    d["orbit_speed"] = sim::length(world.s.v);
    d["surface_speed"] = sim::length(sv_);
    d["vertical_speed"] = vv;
    d["horizontal_speed"] = sim::length(sv_ - up * vv);
    d["periapsis"] = o.periapsis - b.radius;
    d["apoapsis"] = o.apoapsis < 0 ? -1.0 : o.apoapsis - b.radius;
    d["period"] = o.period;
    d["radius"] = b.radius;
    d["delta_v"] = world.deltaV();
    d["g"] = world.feltG;
    d["impact_speed"] = world.impactSpeed;
    d["orbit_dir"] = gv(b.toFixed(sim::normalize(world.s.v), world.t));
    d["surface_dir"] = gv(b.toFixed(sim::normalize(sv_), world.t));
    d["up"] = gv(b.toFixed(up, world.t));
    if (world.body == sim::ENCELADUS) {
        double s, t;
        world.terrain->canyonCoords(b.toFixed(up, world.t), s, t);
        d["canyon_s"] = s;
        d["canyon_t"] = t;
    }
    return d;
}

Basis SpaceSim::ship_basis() const {
    auto ax = [&](Vec3 a) { return gv(world.cur().toFixed(world.q.rotate(a), world.t)); };
    Basis b;
    b.set_column(0, ax({1, 0, 0}));
    b.set_column(1, ax({0, 1, 0}));
    b.set_column(2, ax({0, 0, 1}));
    return b.orthonormalized();
}
Vector3 SpaceSim::to_view(const Vector3& v) const { return gv(world.cur().toFixed(sv(v), world.t)); }

Vector3 SpaceSim::sun_direction() const {
    const auto& T = *world.terrain;
    const Vec3 up = T.canyonDir(18000, 0), along = sim::normalize(T.canyonDir(18100, 0) - up), side = sim::cross(up, along);
    return gv(world.bodies[sim::ENCELADUS].toInertial(sim::normalize(up * 0.66 + side * 0.42 - along * 0.55), 400));
}

Array SpaceSim::sky_bodies() const {
    Array out;
    const double t = world.t;
    const Vec3 self = world.body == sim::SATURN ? world.s.r : world.cur().relState(t).r + world.s.r;
    for (int i = 0; i < int(world.bodies.size()); ++i) {
        if (i == world.body && i == sim::ENCELADUS) continue; // рисуется рельефом
        const auto& b = world.bodies[i];
        Vec3 p = (i == sim::SATURN ? Vec3{} : b.relState(t).r) - self;
        double dist = sim::length(p);
        // Далёкие тела сжимаем к кораблю с сохранением углового размера: они всегда позади рельефа.
        double k = std::min(1.0, 1.2e6 / dist);
        Dictionary d;
        d["name"] = String::utf8(b.name.c_str());
        d["position"] = gv(world.cur().toFixed(p * k, t));
        d["radius"] = b.radius * k;
        out.push_back(d);
    }
    return out;
}

PackedVector3Array SpaceSim::forecast(double seconds, int points) {
    std::vector<Vec3> p;
    world.forecast(seconds, points, p, impact_time);
    const Vec3 me = world.cur().toFixed(world.s.r, world.t);
    PackedVector3Array a;
    a.resize(int64_t(p.size()));
    for (size_t i = 0; i < p.size(); ++i) a.set(int64_t(i), gv(p[i] - me));
    return a;
}

void SpaceSim::worker() {
    std::unique_lock<std::mutex> l(mtx);
    while (true) {
        cv.wait(l, [&] { return stop || !jobs.empty(); });
        if (stop) return;
        size_t best = 0;
        for (size_t i = 1; i < jobs.size(); ++i) if (jobs[i].prio < jobs[best].prio) best = i;
        sim::PatchKey k = jobs[best].key;
        jobs[best] = jobs.back();
        jobs.pop_back();
        busy.insert(k.id());
        l.unlock();
        sim::PatchMesh m = sim::buildPatch(*world.terrain, k); // рельеф неизменен, читать можно из любого потока
        l.lock();
        done.emplace_back(k, std::move(m));
    }
}
int SpaceSim::pending() const {
    std::lock_guard<std::mutex> l(mtx);
    return int(jobs.size() + busy.size());
}

void SpaceSim::set_terrain_material(const Ref<ShaderMaterial>& m, int layers) {
    material = m;
    layers = std::max(256, std::min(layers, 2048));
    Ref<Image> img = Image::create_empty(sim::PatchMesh::T, sim::PatchMesh::T, true, Image::FORMAT_RGH);
    TypedArray<Image> all;
    for (int i = 0; i < layers; ++i) all.push_back(img);
    normals.instantiate();
    normals->create_from_images(all);
    material->set_shader_parameter("nmap", normals);
    for (int i = layers; i-- > 0;) free_layers.push_back(i);
}

void SpaceSim::drop(Node& n) {
    n.mi->queue_free();
    if (n.rocks) n.rocks->queue_free();
    free_layers.push_back(n.layer);
}

bool SpaceSim::take_layer(int& layer) {
    if (free_layers.empty()) { // место кончилось: выбрасываем участки, которые дольше всех не нужны
        std::vector<std::pair<uint64_t, uint64_t>> old;
        for (auto& p : nodes)
            if (p.second.ready && p.second.key.level > 0 && p.second.used + 2 < frame) old.push_back({p.second.used, p.first});
        const size_t cnt = std::min<size_t>(old.size(), 48);
        std::partial_sort(old.begin(), old.begin() + cnt, old.end());
        for (size_t i = 0; i < cnt; ++i) {
            drop(nodes[old[i].second]);
            nodes.erase(old[i].second);
        }
    }
    if (free_layers.empty()) return false;
    layer = free_layers.back();
    free_layers.pop_back();
    return true;
}

void SpaceSim::upload(const sim::PatchKey& k, const sim::PatchMesh& m) {
    int layer;
    if (!take_layer(layer)) return;
    static_assert(sizeof(Vector3) == 12, "ожидается обычная сборка Godot");
    static PackedInt32Array idx;
    static PackedVector2Array uv;
    if (idx.is_empty()) {
        const auto& src = sim::patchIndices();
        idx.resize(int64_t(src.size()));
        // Godot считает лицевой сторону с обходом по часовой стрелке.
        for (size_t i = 0; i < src.size(); i += 3) {
            idx.set(int64_t(i), src[i]);
            idx.set(int64_t(i + 1), src[i + 2]);
            idx.set(int64_t(i + 2), src[i + 1]);
        }
        const auto& u = sim::patchUVs();
        uv.resize(int64_t(u.size() / 2));
        memcpy(uv.ptrw(), u.data(), u.size() * 4);
    }
    PackedVector3Array v, n;
    PackedFloat32Array mo, mo2;
    PackedColorArray st;
    const int64_t cnt = int64_t(m.pos.size() / 3);
    v.resize(cnt);
    n.resize(cnt);
    mo.resize(cnt * 3);
    mo2.resize(cnt * 3);
    st.resize(cnt);
    for (int64_t i = 0; i < cnt; ++i) { // в шейдере умножается обратно на 0.6
        auto q = [&](int c) { return CLAMP(m.steep[size_t(i * 3 + c)] / 0.6f, 0.0f, 1.0f); };
        st.set(i, Color(q(0), q(1), q(2)));
    }
    memcpy(v.ptrw(), m.pos.data(), m.pos.size() * 4);
    memcpy(n.ptrw(), m.nrm.data(), m.nrm.size() * 4);
    memcpy(mo.ptrw(), m.morph.data(), m.morph.size() * 4);
    memcpy(mo2.ptrw(), m.morph2.data(), m.morph2.size() * 4);
    Array a;
    a.resize(Mesh::ARRAY_MAX);
    a[Mesh::ARRAY_VERTEX] = v;
    a[Mesh::ARRAY_NORMAL] = n;
    a[Mesh::ARRAY_TEX_UV] = uv;
    a[Mesh::ARRAY_CUSTOM0] = mo;
    a[Mesh::ARRAY_CUSTOM1] = mo2;
    a[Mesh::ARRAY_COLOR] = st;
    a[Mesh::ARRAY_INDEX] = idx;
    Ref<ArrayMesh> mesh;
    mesh.instantiate();
    mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, a, Array(), Dictionary(),
                                  BitField<Mesh::ArrayFormat>(int64_t(Mesh::ARRAY_CUSTOM_RGB_FLOAT) << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT |
                                                              int64_t(Mesh::ARRAY_CUSTOM_RGB_FLOAT) << Mesh::ARRAY_FORMAT_CUSTOM1_SHIFT));
    mesh->set_custom_aabb(mesh->get_aabb().grow(real_t(m.maxMorph)));

    PackedByteArray px;
    px.resize(int64_t(m.nmap.size() * 2));
    memcpy(px.ptrw(), m.nmap.data(), m.nmap.size() * 2);
    Ref<Image> img = Image::create_from_data(sim::PatchMesh::T, sim::PatchMesh::T, false, Image::FORMAT_RGH, px);
    img->generate_mipmaps();
    normals->update_layer(img, layer);

    MeshInstance3D* mi = memnew(MeshInstance3D);
    mi->set_mesh(mesh);
    mi->set_material_override(material);
    mi->set_visible(false);
    add_child(mi);
    // Смещение участка по модулю 65536 м: узор мелких деталей непрерывен и не теряет точность.
    auto md = [](double x) { return float(x - std::floor(x / 65536) * 65536); };
    mi->set_instance_shader_parameter("patch_off", Vector3(md(m.center.x), md(m.center.y), md(m.center.z)));
    // Граница перехода к родителю и номер грани.
    const double edge = k.level ? split * sim::patchSize(k.parent(), world.terrain->radius()) : 1e12;
    mi->set_instance_shader_parameter("patch_lod", Vector3(float(edge), 1.0f, float(k.face)));

    Node& nd = nodes[k.id()];
    nd.ready = true;
    nd.key = k;
    nd.center = m.center;
    nd.radius = m.radius;
    nd.layer = layer;
    nd.mi = mi;
    nd.used = frame;
    if (!m.rocks.empty() && rock_mesh.is_valid()) {
        Ref<MultiMesh> mm;
        mm.instantiate();
        mm->set_transform_format(MultiMesh::TRANSFORM_3D);
        mm->set_mesh(rock_mesh);
        mm->set_instance_count(int(m.rocks.size()));
        PackedFloat32Array buf;
        buf.resize(int64_t(m.rocks.size() * 12));
        float* w = buf.ptrw();
        const Vector3 up = gv(sim::normalize(m.center));
        const Vector3 side = up.cross(Math::abs(up.y) < 0.9f ? Vector3(0, 1, 0) : Vector3(1, 0, 0)).normalized();
        for (const sim::Rock& r : m.rocks) {
            Basis b(side, up, side.cross(up));
            b = b * Basis(Vector3(0, 1, 0), r.yaw) * Basis(Vector3(1, 0, 0), r.tilt);
            b.scale_local(Vector3(r.size * (0.8f + 0.7f * r.stretch), r.size * 0.75f, r.size));
            for (int i = 0; i < 3; ++i) {
                *w++ = b.rows[i].x; *w++ = b.rows[i].y; *w++ = b.rows[i].z;
                *w++ = float(i == 0 ? r.pos.x : i == 1 ? r.pos.y : r.pos.z);
            }
        }
        mm->set_buffer(buf);
        nd.rocks = memnew(MultiMeshInstance3D);
        nd.rocks->set_multimesh(mm);
        nd.rocks->set_material_override(rock_material);
        nd.rocks->set_visible(false);
        add_child(nd.rocks);
    }
}

void SpaceSim::visit(const sim::PatchKey& k, const Vec3& cam, std::vector<uint64_t>& out, std::vector<Job>& want, std::vector<uint64_t>& rocks) {
    Node& n = nodes[k.id()];
    n.used = frame;
    const double R = world.terrain->radius(), low = R - 2200, high = R + 2800, size = sim::patchSize(k, R);
    const double dist = std::max(0.0, sim::length(cam - n.center) - n.radius), rc = std::max(sim::length(cam), low + 1);
    if (dist > std::sqrt(rc * rc - low * low) + std::sqrt(high * high - low * low)) return; // за горизонтом
    if (n.rocks && dist < ROCK_RANGE) rocks.push_back(k.id());
    if (k.level < MAX_LEVEL && dist < PREFETCH * split * size) {
        bool all = true;
        for (int i = 0; i < 4; ++i) {
            sim::PatchKey c = k.child(i);
            auto it = nodes.find(c.id());
            if (it == nodes.end() || !it->second.ready) {
                all = false;
                want.push_back({dist / size + k.level * 0.02, c});
            } else {
                it->second.used = frame;
            }
        }
        if (all && dist < split * size) {
            for (int i = 0; i < 4; ++i) visit(k.child(i), cam, out, want, rocks);
            return;
        }
        if (dist < split * size) ++late_count;
    }
    out.push_back(k.id());
}

void SpaceSim::update_terrain(const Vector3& camera_offset, double dt) {
    ++frame;
    late_count = 0;
    const Vec3 me = world.cur().toFixed(world.s.r, world.t);
    if (world.body != origin_body || sim::length(me - origin) > REBASE) {
        origin = me;
        origin_body = world.body;
    }
    ship_off = gv(me - origin);
    if (world.body != sim::ENCELADUS) {
        for (uint64_t id : shown) nodes[id].mi->set_visible(false);
        for (uint64_t id : rocks_shown) nodes[id].rocks->set_visible(false);
        shown.clear();
        rocks_shown.clear();
        drawn_count = 0;
        return;
    }
    const auto t0 = std::chrono::steady_clock::now();
    while (true) {
        std::pair<sim::PatchKey, sim::PatchMesh> got;
        {
            std::lock_guard<std::mutex> l(mtx);
            if (done.empty()) break;
            busy.erase(done.front().first.id());
            got = std::move(done.front());
            done.pop_front();
        }
        auto it = nodes.find(got.first.id());
        if (it == nodes.end() || !it->second.ready) upload(got.first, got.second);
        if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() > UPLOAD_BUDGET_MS) break;
    }
    for (int f = 0; f < 6; ++f) { // корневые участки нужны всегда
        sim::PatchKey k{f, 0, 0, 0};
        if (!nodes.count(k.id())) upload(k, sim::buildPatch(*world.terrain, k));
    }
    const Vec3 cam = me + sv(camera_offset);
    const Vector3 cam_pos = ship_off + camera_offset;
    material->set_shader_parameter("cam_pos", cam_pos);
    if (rock_material.is_valid()) rock_material->set_shader_parameter("cam_pos", cam_pos);
    std::vector<uint64_t> next, rocks;
    std::vector<Job> want;
    for (int f = 0; f < 6; ++f) visit({f, 0, 0, 0}, cam, next, want, rocks);
    {
        std::lock_guard<std::mutex> l(mtx);
        jobs.clear(); // очередь каждый кадр новая: устаревшие запросы отпадают сами
        for (auto& w : want) if (!busy.count(w.key.id())) jobs.push_back(w);
    }
    cv.notify_all();
    for (uint64_t id : next) {
        Node& n = nodes[id];
        n.fresh = n.shown_at + 1 != frame;
        n.shown_at = frame;
    }
    for (uint64_t id : shown) {
        auto it = nodes.find(id);
        if (it != nodes.end() && it->second.shown_at != frame) it->second.mi->set_visible(false);
    }
    for (uint64_t id : next) {
        Node& n = nodes[id];
        const bool fresh = n.fresh;
        if (fresh) {
            const Node& p = nodes[n.key.parent().id()];
            // Участок догрузился позже, чем был нужен: начинаем с формы родителя и плавно уточняем.
            n.fade = p.shown_at + 1 == frame && n.key.level ? 0.0 : 1.0;
            const Node& g = nodes[p.key.parent().id()];
            n.mi->set_instance_shader_parameter("patch_tex", Vector4(float(n.layer), float(p.layer), 0.5f * (n.key.x & 1), 0.5f * (n.key.y & 1)));
            const bool two = n.key.level >= 2; // у первого уровня деда нет, вместо него родитель
            n.mi->set_instance_shader_parameter("patch_tex2", two ? Vector4(float(g.layer), 0.25f * (n.key.x & 3), 0.25f * (n.key.y & 3), 0.25f)
                                                                  : Vector4(float(p.layer), 0.5f * (n.key.x & 1), 0.5f * (n.key.y & 1), 0.5f));
            n.mi->set_visible(true);
        }
        if (fresh || n.fade < 1) {
            if (!fresh) n.fade = std::min(1.0, n.fade + dt / FADE_SECONDS);
            const double edge = n.key.level ? split * sim::patchSize(n.key.parent(), world.terrain->radius()) : 1e12;
            n.mi->set_instance_shader_parameter("patch_lod", Vector3(float(edge), float(n.fade), float(n.key.face)));
        }
        n.mi->set_position(gv(n.center - origin));
    }
    for (uint64_t id : rocks_shown) {
        auto it = nodes.find(id);
        if (it != nodes.end() && it->second.used != frame) it->second.rocks->set_visible(false);
    }
    for (uint64_t id : rocks) {
        nodes[id].rocks->set_position(gv(nodes[id].center - origin));
        nodes[id].rocks->set_visible(true);
    }
    rocks_shown.swap(rocks);
    shown.swap(next);
    drawn_count = int(shown.size());
}

void SpaceSim::_bind_methods() {
    ClassDB::bind_method(D_METHOD("configure", "config"), &SpaceSim::configure);
    ClassDB::bind_method(D_METHOD("set_controls", "stick", "rcs", "throttle", "damp", "hold", "surface_frame"), &SpaceSim::set_controls);
    ClassDB::bind_method(D_METHOD("advance", "dt", "warp"), &SpaceSim::advance);
    ClassDB::bind_method(D_METHOD("set_bot", "on"), &SpaceSim::set_bot);
    ClassDB::bind_method(D_METHOD("get_bot"), &SpaceSim::get_bot);
    ClassDB::bind_method(D_METHOD("reset_canyon", "s_along", "altitude"), &SpaceSim::reset_canyon);
    ClassDB::bind_method(D_METHOD("telemetry"), &SpaceSim::telemetry);
    ClassDB::bind_method(D_METHOD("ship_basis"), &SpaceSim::ship_basis);
    ClassDB::bind_method(D_METHOD("to_view", "inertial"), &SpaceSim::to_view);
    ClassDB::bind_method(D_METHOD("sky_bodies"), &SpaceSim::sky_bodies);
    ClassDB::bind_method(D_METHOD("forecast", "seconds", "points"), &SpaceSim::forecast);
    ClassDB::bind_method(D_METHOD("sun_direction"), &SpaceSim::sun_direction);
    ClassDB::bind_method(D_METHOD("set_detail", "detail"), &SpaceSim::set_detail);
    ClassDB::bind_method(D_METHOD("get_impact_time"), &SpaceSim::get_impact_time);
    ClassDB::bind_method(D_METHOD("set_terrain_material", "material", "cache_layers"), &SpaceSim::set_terrain_material);
    ClassDB::bind_method(D_METHOD("update_terrain", "camera_offset", "dt"), &SpaceSim::update_terrain);
    ClassDB::bind_method(D_METHOD("set_rocks", "mesh", "material"), &SpaceSim::set_rocks);
    ClassDB::bind_method(D_METHOD("cached"), &SpaceSim::cached);
    ClassDB::bind_method(D_METHOD("pending"), &SpaceSim::pending);
    ClassDB::bind_method(D_METHOD("ship_offset"), &SpaceSim::ship_offset);
    ClassDB::bind_method(D_METHOD("combat_start", "config", "seed", "mine", "his"), &SpaceSim::combat_start);
    ClassDB::bind_method(D_METHOD("combat_stop"), &SpaceSim::combat_stop);
    ClassDB::bind_method(D_METHOD("in_combat"), &SpaceSim::in_combat);
    ClassDB::bind_method(D_METHOD("combat_command", "launch", "decoy", "silent", "radar", "fire", "weapon", "at_missile", "salvo"), &SpaceSim::combat_command);
    ClassDB::bind_method(D_METHOD("catalog"), &SpaceSim::catalog);
    ClassDB::bind_method(D_METHOD("combat_reload", "type"), &SpaceSim::combat_reload);
    ClassDB::bind_method(D_METHOD("combat_state"), &SpaceSim::combat_state);
    ClassDB::bind_method(D_METHOD("max_warp"), &SpaceSim::max_warp);
    ClassDB::bind_method(D_METHOD("drawn"), &SpaceSim::drawn);
    ClassDB::bind_method(D_METHOD("late"), &SpaceSim::late);
}
