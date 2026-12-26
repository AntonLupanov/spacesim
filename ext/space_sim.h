#pragma once
#include "../core/bot.h"
#include "../core/combat.h"
#include "../core/lod.h"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/texture2d_array.hpp>

// Мост между ядром и Godot. Мир рисуется в осях текущего спутника. Начало координат стоит на месте и переносится
// к кораблю раз в несколько километров: если двигать его каждый кадр, сетка теней ползёт и тени дрожат.
// Все большие числа остаются в ядре (double), в Godot попадают только разности.
class SpaceSim : public godot::Node3D {
    GDCLASS(SpaceSim, godot::Node3D)
public:
    SpaceSim();
    ~SpaceSim() override;

    void configure(const godot::Dictionary& cfg);
    void set_controls(const godot::Vector3& stick, const godot::Vector3& rcs, double throttle, bool damp, int hold, bool surface_frame);
    double advance(double dt, double warp); // возвращает действительное ускорение времени
    void set_bot(bool on) { bot_on = on; }
    bool get_bot() const { return bot_on; }
    void reset_canyon(double s_along, double altitude);

    // Бой. Команды копятся до ближайшего шага.
    void combat_start(const godot::Dictionary& cfg, int seed, const godot::Dictionary& mine, const godot::Dictionary& his); // комплекты: {hull, weapons}
    godot::Dictionary catalog() const; // корпуса, оружие и готовые наборы для меню
    void combat_stop() { fight.reset(); }
    bool in_combat() const { return fight != nullptr; }
    void combat_command(bool launch, bool decoy, bool silent, bool radar, bool fire, int weapon, bool at_missile, int salvo);
    void combat_reload(int type);
    godot::Dictionary combat_state(); // только то, что видит игрок; события отдаются один раз
    double max_warp() const { return fight ? fight->maxWarp() : 1e9; }

    godot::Dictionary telemetry() const;
    godot::Basis ship_basis() const;
    godot::Vector3 ship_offset() const { return ship_off; } // место корабля относительно начала координат Godot
    godot::Vector3 to_view(const godot::Vector3& inertial) const; // направление -> оси мира Godot
    godot::Array sky_bodies() const;
    godot::PackedVector3Array forecast(double seconds, int points);
    godot::Vector3 sun_direction() const; // неподвижные оси; подобрано так, чтобы ущелье было освещено
    void set_detail(double d) { split = d; }
    double get_impact_time() const { return impact_time; }

    void set_terrain_material(const godot::Ref<godot::ShaderMaterial>& m, int cache_layers);
    void set_rocks(const godot::Ref<godot::Mesh>& mesh, const godot::Ref<godot::ShaderMaterial>& m) { rock_mesh = mesh; rock_material = m; }
    void update_terrain(const godot::Vector3& camera_offset, double dt);
    int pending() const;
    int cached() const { return int(nodes.size()); }
    int drawn() const { return drawn_count; }
    int late() const { return late_count; } // участков, показанных грубее нужного: детали ещё не готовы

protected:
    static void _bind_methods();

private:
    struct Node {
        bool ready = false;
        sim::PatchKey key;
        sim::Vec3 center;
        double radius = 0, fade = 1;
        int layer = 0;
        godot::MeshInstance3D* mi = nullptr;
        godot::MultiMeshInstance3D* rocks = nullptr;
        uint64_t used = 0, shown_at = 0;
        bool fresh = false; // только что появился на экране
    };
    sim::Sim world;
    sim::Input input;
    sim::CanyonBot bot;
    bool bot_on = false;
    std::unique_ptr<sim::Combat> fight;
    sim::Pilot foe_pilot{1}, my_pilot{0};
    sim::Command order;
    int hold_mode = 0;
    sim::Vec3 fight_nose(); // куда держать нос в бою: цель, поперёк ракеты, против относительной скорости
    double impact_time = -1;

    godot::Ref<godot::ShaderMaterial> material;
    std::unordered_map<uint64_t, Node> nodes;
    std::vector<uint64_t> shown;
    uint64_t frame = 0;
    sim::Vec3 origin;
    int origin_body = -1;
    godot::Vector3 ship_off;
    int drawn_count = 0, late_count = 0;
    double split = 2.6; // чем больше, тем детальнее вдали
    std::vector<int> free_layers;
    std::vector<uint64_t> rocks_shown;
    godot::Ref<godot::Texture2DArray> normals;
    godot::Ref<godot::Mesh> rock_mesh;
    godot::Ref<godot::ShaderMaterial> rock_material;

    std::vector<std::thread> workers;
    mutable std::mutex mtx;
    std::condition_variable cv;
    struct Job { double prio; sim::PatchKey key; };
    std::vector<Job> jobs;
    std::deque<std::pair<sim::PatchKey, sim::PatchMesh>> done;
    std::unordered_set<uint64_t> busy; // строятся или ждут загрузки в Godot
    bool stop = false;

    void worker();
    bool take_layer(int& layer);
    void drop(Node& n);
    void upload(const sim::PatchKey& k, const sim::PatchMesh& m);
    void visit(const sim::PatchKey& k, const sim::Vec3& cam, std::vector<uint64_t>& out, std::vector<Job>& want, std::vector<uint64_t>& rocks);
};
