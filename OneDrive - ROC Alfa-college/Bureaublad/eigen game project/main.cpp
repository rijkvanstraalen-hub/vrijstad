#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <exception>
#include <stdexcept>
#include <string>

#include "Game.hpp"
#include "VulkanRenderer.hpp"

namespace {
constexpr int WindowWidth=1280;
constexpr int WindowHeight=800;
bool keys[256]{};
vrijstad::VulkanRenderer* activeRenderer{};
float mouseDeltaX{};
float mouseDeltaY{};
bool mouseCaptured{};
bool mouseCaptureFailed{};
int hiddenCursorCalls{};

bool UpdateMouseClip(HWND window,bool recenter) {
    RECT client{};
    if(!GetClientRect(window,&client)) return false;
    if(client.right<=client.left||client.bottom<=client.top) return true;
    POINT topLeft{client.left,client.top},bottomRight{client.right,client.bottom};
    if(!ClientToScreen(window,&topLeft)||!ClientToScreen(window,&bottomRight)) return false;
    RECT bounds{topLeft.x,topLeft.y,bottomRight.x,bottomRight.y};
    if(!ClipCursor(&bounds)) return false;
    if(recenter) {
        const int centerX=(topLeft.x+bottomRight.x)/2;
        const int centerY=(topLeft.y+bottomRight.y)/2;
        if(!SetCursorPos(centerX,centerY)) return false;
    }
    return true;
}

void ReleaseMouse() {
    if(!mouseCaptured) return;
    ClipCursor(nullptr);
    while(hiddenCursorCalls>0) {
        ShowCursor(TRUE);
        --hiddenCursorCalls;
    }
    mouseCaptured=false;
    mouseDeltaX=mouseDeltaY=0;
}

bool CaptureMouse(HWND window) {
    if(mouseCaptured) return UpdateMouseClip(window,true);
    if(!UpdateMouseClip(window,true)) return false;
    mouseCaptured=true;
    int visibility=ShowCursor(FALSE);
    ++hiddenCursorCalls;
    while(visibility>=0) {
        visibility=ShowCursor(FALSE);
        ++hiddenCursorCalls;
    }
    return true;
}

LRESULT CALLBACK WindowProcedure(HWND window,UINT message,WPARAM key,LPARAM details) {
    switch(message) {
        case WM_SIZE:
            if(activeRenderer) activeRenderer->NotifyResize();
            if(mouseCaptured&&!UpdateMouseClip(window,false)) mouseCaptureFailed=true;
            return 0;
        case WM_ACTIVATEAPP:
            if(key) mouseCaptureFailed=!CaptureMouse(window);
            else {
                ReleaseMouse();
                mouseCaptureFailed=false;
                std::fill(keys,keys+256,false);
            }
            return 0;
        case WM_KEYDOWN:
            if(key<256) keys[key]=true;
            return 0;
        case WM_KEYUP:
            if(key<256) keys[key]=false;
            return 0;
        case WM_INPUT: {
            RAWINPUT input{};
            UINT size=sizeof(input);
            const UINT read=GetRawInputData(reinterpret_cast<HRAWINPUT>(details),RID_INPUT,
                                            &input,&size,sizeof(RAWINPUTHEADER));
            if(read==sizeof(RAWINPUT)&&input.header.dwType==RIM_TYPEMOUSE) {
                mouseDeltaX+=static_cast<float>(input.data.mouse.lLastX);
                mouseDeltaY+=static_cast<float>(input.data.mouse.lLastY);
                if(mouseCaptured&&!UpdateMouseClip(window,true)) mouseCaptureFailed=true;
            }
            return DefWindowProcW(window,message,key,details);
        }
        case WM_CLOSE:
            DestroyWindow(window);
            return 0;
        case WM_DESTROY:
            ReleaseMouse();
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(window,message,key,details);
    }
}

HWND CreateGameWindow(HINSTANCE instance) {
    WNDCLASSEXW windowClass{};
    windowClass.cbSize=sizeof(windowClass);
    windowClass.style=CS_OWNDC;
    windowClass.lpfnWndProc=WindowProcedure;
    windowClass.hInstance=instance;
    windowClass.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    windowClass.lpszClassName=L"VrijstadVulkanWindow";
    if(!RegisterClassExW(&windowClass)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)
        throw std::runtime_error("Could not register the game window");

    RECT bounds{0,0,WindowWidth,WindowHeight};
    const DWORD style=WS_OVERLAPPEDWINDOW;
    AdjustWindowRect(&bounds,style,FALSE);
    HWND window=CreateWindowExW(0,windowClass.lpszClassName,L"Vrijstad 3D - Vulkan 1.4",
        style,CW_USEDEFAULT,CW_USEDEFAULT,bounds.right-bounds.left,bounds.bottom-bounds.top,
        nullptr,nullptr,instance,nullptr);
    if(!window) throw std::runtime_error("Could not create the game window");
    RAWINPUTDEVICE mouse{0x01,0x02,0,window};
    if(!RegisterRawInputDevices(&mouse,1,sizeof(mouse)))
        throw std::runtime_error("Could not initialize mouse-look input");
    ShowWindow(window,SW_SHOW);
    UpdateWindow(window);
    return window;
}
}

int main() {
    HWND window=nullptr;
    try {
        const HINSTANCE instance=GetModuleHandleW(nullptr);
        window=CreateGameWindow(instance);
        if(!CaptureMouse(window))
            throw std::runtime_error("Could not capture the mouse for camera control");
        vrijstad::VulkanRenderer renderer;
        activeRenderer=&renderer;
        renderer.Initialize(window,instance);
        vrijstad::Game game;
        bool eWasDown=false;
        auto previous=std::chrono::steady_clock::now();
        bool running=true;
        while(running) {
            MSG message{};
            while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
                if(message.message==WM_QUIT) running=false;
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            if(!running) break;
            if(mouseCaptureFailed)
                throw std::runtime_error("Could not capture the mouse for camera control");
            if(keys[VK_ESCAPE]) {PostMessageW(window,WM_CLOSE,0,0);continue;}
            if(keys['E']&&!eWasDown) game.ToggleVehicle();
            eWasDown=keys['E'];

            const auto now=std::chrono::steady_clock::now();
            const float dt=std::min(std::chrono::duration<float>(now-previous).count(),0.033f);
            previous=now;
            if(mouseDeltaX!=0||mouseDeltaY!=0) {
                game.Look(mouseDeltaX,mouseDeltaY);
                mouseDeltaX=0;
                mouseDeltaY=0;
            }
            game.Update(dt,keys);
            RECT client{};
            GetClientRect(window,&client);
            const uint32_t width=static_cast<uint32_t>(std::max(1L,client.right-client.left));
            const uint32_t height=static_cast<uint32_t>(std::max(1L,client.bottom-client.top));
            renderer.Draw(game.BuildFrame(width,height));
        }
        activeRenderer=nullptr;
        DestroyWindow(window);
        return 0;
    } catch(const std::exception& error) {
        MessageBoxA(window,error.what(),"Vrijstad - start error",MB_OK|MB_ICONERROR);
        activeRenderer=nullptr;
        if(window&&IsWindow(window)) DestroyWindow(window);
        return 1;
    }
}
