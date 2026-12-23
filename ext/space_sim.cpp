#include "space_sim.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;
using sim::Vec3;

static Vector3 gv(const Vec3& v) { return Vector3(real_t(v.x), real_t(v.y), real_t(v.z)); }
static Vec3 sv(const Vector3& v) { return {v.x, v.y, v.z}; }

static constexpr int MAX_LEVEL = 11;       // клетка около 1,5 м
static constexpr int UPLOADS_PER_FRAME = 5;
static constexpr uint64_t KEEP_FRAMES = 600;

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
    input.hold = sim::Hold(hold);
    input.surfaceFrame = surf;
}

double SpaceSim::advance(double dt, double warp) {
    double left = 0;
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
    return gv(world.bodies[sim::ENCELADUS].toInertial(sim::normalize(up * 0.78 + side * 0.48 - along * 0.4), 400));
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

void SpaceSim::upload(const sim::PatchKey& k, const sim::PatchMesh& m) {
    static PackedInt32Array idx;
    if (idx.is_empty()) {
        const auto& src = sim::patchIndices();
        idx.resize(int64_t(src.size()));
        // Godot считает лицевой сторону с обходом по часовой стрелке.
        for (size_t i = 0; i < src.size(); i += 3) {
            idx.set(int64_t(i), src[i]);
            idx.set(int64_t(i + 1), src[i + 2]);
            idx.set(int64_t(i + 2), src[i + 1]);
        }
    }
    PackedVector3Array v, n;
    const int64_t cnt = int64_t(m.pos.size() / 3);
    v.resize(cnt);
    n.resize(cnt);
    static_assert(sizeof(Vector3) == 12, "ожидается обычная сборка Godot");
    memcpy(v.ptrw(), m.pos.data(), m.pos.size() * 4);
    memcpy(n.ptrw(), m.nrm.data(), m.nrm.size() * 4);
    Array a;
    a.resize(Mesh::ARRAY_MAX);
    a[Mesh::ARRAY_VERTEX] = v;
    a[Mesh::ARRAY_NORMAL] = n;
    a[Mesh::ARRAY_INDEX] = idx;
    Ref<ArrayMesh> mesh;
    mesh.instantiate();
    mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, a);
    MeshInstance3D* mi = memnew(MeshInstance3D);
    mi->set_mesh(mesh);
    mi->set_material_override(material);
    mi->set_visible(false);
    add_child(mi);
    // Смещение участка по модулю 1024 м: узор мелких деталей непрерывен и не теряет точность.
    auto md = [](double x) { return float(x - std::floor(x / 1024) * 1024); };
    mi->set_instance_shader_parameter("patch_off", Vector3(md(m.center.x), md(m.center.y), md(m.center.z)));
    mi->set_instance_shader_parameter("patch_up", gv(sim::normalize(m.center)));
    Node& nd = nodes[k.id()];
    nd.ready = true;
    nd.key = k;
    nd.center = m.center;
    nd.radius = m.radius;
    nd.mi = mi;
    nd.used = frame;
}

void SpaceSim::visit(const sim::PatchKey& k, const Vec3& cam, std::vector<uint64_t>& out, std::vector<Job>& want) {
    Node& n = nodes[k.id()];
    n.used = frame;
    const double R = world.terrain->radius(), low = R - 2200, high = R + 2800;
    const double dist = std::max(0.0, sim::length(cam - n.center) - n.radius), rc = std::max(sim::length(cam), low + 1);
    if (dist > std::sqrt(rc * rc - low * low) + std::sqrt(high * high - low * low)) return; // за горизонтом
    if (k.level < MAX_LEVEL && dist < split * sim::patchSize(k, R)) {
        bool all = true;
        for (int i = 0; i < 4; ++i) {
            sim::PatchKey c = k.child(i);
            auto it = nodes.find(c.id());
            if (it == nodes.end() || !it->second.ready) {
                all = false;
                want.push_back({dist / sim::patchSize(k, R) + k.level * 0.05, c});
            } else {
                it->second.used = frame;
            }
        }
        if (all) {
            for (int i = 0; i < 4; ++i) visit(k.child(i), cam, out, want);
            return;
        }
    }
    out.push_back(k.id());
}

void SpaceSim::update_terrain(const Vector3& camera_offset) {
    ++frame;
    if (world.body != sim::ENCELADUS) {
        for (uint64_t id : shown) nodes[id].mi->set_visible(false);
        shown.clear();
        drawn_count = 0;
        return;
    }
    std::vector<std::pair<sim::PatchKey, sim::PatchMesh>> got;
    {
        std::lock_guard<std::mutex> l(mtx);
        for (int i = 0; i < UPLOADS_PER_FRAME && !done.empty(); ++i) {
            busy.erase(done.front().first.id());
            got.push_back(std::move(done.front()));
            done.pop_front();
        }
    }
    for (auto& g : got) if (!nodes.count(g.first.id()) || !nodes[g.first.id()].ready) upload(g.first, g.second);
    for (int f = 0; f < 6; ++f) { // корневые участки нужны всегда
        sim::PatchKey k{f, 0, 0, 0};
        if (!nodes.count(k.id())) upload(k, sim::buildPatch(*world.terrain, k));
    }
    const Vec3 me = world.cur().toFixed(world.s.r, world.t), cam = me + sv(camera_offset);
    std::vector<uint64_t> next;
    std::vector<Job> want;
    for (int f = 0; f < 6; ++f) visit({f, 0, 0, 0}, cam, next, want);
    {
        std::lock_guard<std::mutex> l(mtx);
        jobs.clear(); // очередь каждый кадр новая: устаревшие запросы отпадают сами
        for (auto& w : want) if (!busy.count(w.key.id())) jobs.push_back(w);
    }
    cv.notify_all();
    for (uint64_t id : shown) nodes[id].mi->set_visible(false);
    for (uint64_t id : next) {
        Node& n = nodes[id];
        n.mi->set_position(gv(n.center - me));
        n.mi->set_visible(true);
    }
    shown.swap(next);
    drawn_count = int(shown.size());
    if (frame % 60 == 0)
        for (auto it = nodes.begin(); it != nodes.end();) {
            if (it->second.key.level > 0 && it->second.used + KEEP_FRAMES < frame) {
                it->second.mi->queue_free();
                it = nodes.erase(it);
            } else {
                ++it;
            }
        }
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
    ClassDB::bind_method(D_METHOD("set_terrain_material", "material"), &SpaceSim::set_terrain_material);
    ClassDB::bind_method(D_METHOD("update_terrain", "camera_offset"), &SpaceSim::update_terrain);
    ClassDB::bind_method(D_METHOD("pending"), &SpaceSim::pending);
    ClassDB::bind_method(D_METHOD("drawn"), &SpaceSim::drawn);
}
