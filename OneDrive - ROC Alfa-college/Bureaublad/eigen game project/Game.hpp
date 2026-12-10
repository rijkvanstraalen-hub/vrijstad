#pragma once

#include <cstdint>
#include <vector>

namespace vrijstad {

struct Color {
    float r, g, b, a;
};

struct Vertex {
    float x, y, z;
    float r, g, b, a;
};

struct Matrix4 {
    float values[16]{};
};

struct RenderFrame {
    std::vector<Vertex> vertices;
    uint32_t worldVertexCount{};
    Matrix4 viewProjection{};
};

class Game {
public:
    Game();
    ~Game();
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;
    void Update(float deltaSeconds, const bool* keys);
    void ToggleVehicle();
    void Look(float deltaX, float deltaY);
    RenderFrame BuildFrame(uint32_t width, uint32_t height) const;

private:
    struct Data;
    Data* data_;
};

}
