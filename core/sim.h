#pragma once
#include "system.h"
#include "terrain.h"
#include <memory>

namespace sim {
// Все числа — стартовые, правятся по ходу тестов (game/config.json).
struct ShipParams {
    double dryMass = 41000, propellant = 9000; // кг; 9 т при 100 км/с дают около 20 км/с
    double exhaust = 100000;                   // скорость истечения, м/с
    double maxAccelG = 6;                      // маршевый при полной массе
    double rcsAccelG = 0.6;
    double maxRate = 1.2, angAccel = 2.5;      // рад/с, рад/с^2
    double contactHeight = 4;                  // от центра до опор, м
    double landMaxV = 6, landMaxH = 3;         // м/с
};
enum class Hold { None, Prograde, Retrograde, Up, Face };
struct Input {
    Vec3 stick;          // тангаж (+ нос вверх), рыскание (+ влево), крен (+ влево), [-1..1]
    Vec3 rcs;            // вправо, вверх, назад — в осях корабля, [-1..1]
    double throttle = 0; // [0..1]
    bool damp = true;    // гасить вращение
    Hold hold = Hold::None;
    bool surfaceFrame = true; // относительно чего считать прогрейд
    Vec3 face;                // для Hold::Face: куда смотреть, инерциальные оси
};
enum class Status { Flying, Landed, Crashed };

class Sim {
public:
    explicit Sim(std::shared_ptr<Terrain> shared = nullptr); // рельеф у всех кораблей общий
    ShipParams ship;
    std::vector<Body> bodies;
    std::shared_ptr<Terrain> terrain; // рельеф есть только у Энцелада

    double t = 0;
    int body = ENCELADUS;
    State s; // инерциальная система текущего тела
    Quat q;  // оси корабля -> инерциальные
    Vec3 w;  // угловая скорость в осях корабля
    double propellant = 9000;
    Status status = Status::Flying;
    double impactSpeed = 0;
    double feltG = 0;

    void startCanyonApproach(double sAlong = -40000, double altitude = 8000);
    void startOrbit(int body, double altitude);
    // Продвинуть мир на dt секунд времени игры. warp > 1 только подсказывает, что шаг крупный.
    void step(double dt, const Input& in);
    double maxWarp(const Input& in) const;

    const Body& cur() const { return bodies[body]; }
    double mass() const { return ship.dryMass + propellant; }
    double deltaV() const { return ship.exhaust * std::log(mass() / ship.dryMass); }
    Vec3 forward() const { return q.rotate({0, 0, -1}); }
    Vec3 surfVel() const { return s.v - cur().surfaceVel(s.r); }
    double altitude() const { return length(s.r) - cur().radius; } // над средним радиусом
    double groundHeight(const Vec3& rInertial, double time) const;
    double clearance() const { return altitude() - groundHeight(s.r, t); }

    // Прогноз свободного полёта в осях, связанных с поверхностью. Возвращает true, если впереди удар.
    bool forecast(double maxTime, int maxPoints, std::vector<Vec3>& fixedPoints, double& impactTime) const;

private:
    void rotateShip(double dt, const Input& in);
    void checkSoi();
    bool checkGround();
    Vec3 landedFixed;
    Quat landedQ;
};
} // namespace sim
