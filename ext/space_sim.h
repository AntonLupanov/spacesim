#pragma once
#include "../core/bot.h"
#include "../core/lod.h"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/shader_material.hpp>

// Мост между ядром и Godot. Мир рисуется в осях текущего спутника, начало координат — в центре корабля:
// все большие числа остаются в ядре (double), в Godot попадают только разности.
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

    godot::Dictionary telemetry() const;
    godot::Basis ship_basis() const;
    godot::Vector3 to_view(const godot::Vector3& inertial) const; // направление -> оси мира Godot
    godot::Array sky_bodies() const;
    godot::PackedVector3Array forecast(double seconds, int points);
    godot::Vector3 sun_direction() const; // неподвижные оси; подобрано так, чтобы ущелье было освещено
    void set_detail(double d) { split = d; }
    double get_impact_time() const { return impact_time; }

    void set_terrain_material(const godot::Ref<godot::ShaderMaterial>& m) { material = m; }
    void update_terrain(const godot::Vector3& camera_offset);
    int pending() const;
    int drawn() const { return drawn_count; }

protected:
    static void _bind_methods();

private:
    struct Node {
        bool ready = false;
        sim::PatchKey key;
        sim::Vec3 center;
        double radius = 0;
        godot::MeshInstance3D* mi = nullptr;
        uint64_t used = 0;
    };
    sim::Sim world;
    sim::Input input;
    sim::CanyonBot bot;
    bool bot_on = false;
    double impact_time = -1;

    godot::Ref<godot::ShaderMaterial> material;
    std::unordered_map<uint64_t, Node> nodes;
    std::vector<uint64_t> shown;
    uint64_t frame = 0;
    int drawn_count = 0;
    double split = 2.2; // чем больше, тем детальнее вдали

    std::vector<std::thread> workers;
    mutable std::mutex mtx;
    std::condition_variable cv;
    struct Job { double prio; sim::PatchKey key; };
    std::vector<Job> jobs;
    std::deque<std::pair<sim::PatchKey, sim::PatchMesh>> done;
    std::unordered_set<uint64_t> busy; // строятся или ждут загрузки в Godot
    bool stop = false;

    void worker();
    void upload(const sim::PatchKey& k, const sim::PatchMesh& m);
    void visit(const sim::PatchKey& k, const sim::Vec3& cam, std::vector<uint64_t>& out, std::vector<Job>& want);
};
