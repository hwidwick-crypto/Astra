#pragma once
#include <array>
#include <cstdint>
#include <random>
#include <vector>

namespace winter {
struct Vec {
    float x = 0, y = 0;
    Vec operator+(Vec v) const { return {x + v.x, y + v.y}; }
    Vec operator-(Vec v) const { return {x - v.x, y - v.y}; }
    Vec operator*(float s) const { return {x * s, y * s}; }
};
float Length(Vec v);
struct ShelfSpec { int id; float left, right, y; };
struct Shelf {
    int id = 0;
    float left = 0, right = 0, y = 0;
    std::array<float, 112> depth{};
    float height(float x) const;
};
struct Flake { Vec p, v; float radius = 1, phase = 0, alpha = 1; };
struct Particle { Vec p, v; float life = 0, total = 1, radius = 1; bool gold = false; };
struct Ball {
    int id = 0;
    Vec p, velocity;
    float radius = 10;
    bool resting = false;
};
struct Input {
    Vec mouse, delta;
    bool pressed = false, held = false, released = false, cancel = false;
    bool blocked = false, rightPressed = false;
};
struct Snowman {
    std::array<int, 3> ids{{-1, -1, -1}};
    float celebration = 0;
    bool active() const { return ids[0] != -1; }
};
class World {
public:
    World();
    void configure(float width, float height, const std::vector<ShelfSpec>& specs);
    void update(float dt, const Input& input, float density = .7f);
    void reset();
    void burst(Vec p, int count = 30, bool gold = false);
    int addBall(Vec p, float radius);
    const Ball* find(int id) const;
    bool dragging() const { return heldId_ != -1; }
    int heldId() const { return heldId_; }
    bool consumeSnowmanEvent();
    std::vector<Flake> flakes;
    std::vector<Shelf> shelves;
    std::vector<Particle> particles;
    std::vector<Ball> balls;
    Snowman snowman;
    float time = 0, width = 1120, height = 760;
private:
    float random(float low, float high);
    void respawn(Flake& flake, bool anywhere);
    void updateBalls(float dt);
    void detectSnowman();
    std::mt19937 rng_{0x52414745};
    int nextId_ = 1, heldId_ = -1;
    Vec holdOffset_{}, originalPosition_{};
    float holdAge_ = 0;
    bool gathering_ = false, snowmanEvent_ = false;
};
}
