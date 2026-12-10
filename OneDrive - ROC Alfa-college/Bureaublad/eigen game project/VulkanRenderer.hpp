#pragma once

#include <windows.h>

#include "Game.hpp"

namespace vrijstad {

class VulkanRenderer {
public:
    VulkanRenderer();
    ~VulkanRenderer();
    VulkanRenderer(const VulkanRenderer&) = delete;
    VulkanRenderer& operator=(const VulkanRenderer&) = delete;

    void Initialize(HWND window, HINSTANCE instance);
    void Draw(const RenderFrame& frame);
    void NotifyResize();
    void Shutdown();

private:
    struct Data;
    Data* data_;
};

}
