cmake_minimum_required(VERSION 3.16)
project(vrijstad_cpp LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR
        "Vrijstad uses the Win32 Vulkan surface and must be configured with a native Windows compiler. "
        "In VS Code, select the 'Windows (MSYS2 UCRT64)' CMake configure preset.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_path(VULKAN_INCLUDE_DIR vulkan/vulkan.h
    HINTS
        "$ENV{VULKAN_SDK}/Include"
        "C:/VulkanSDK/1.4.363.0/Include"
        "/c/VulkanSDK/1.4.363.0/Include")
find_library(VULKAN_LIBRARY NAMES vulkan-1
    HINTS
        "$ENV{VULKAN_SDK}/Lib"
        "C:/VulkanSDK/1.4.363.0/Lib"
        "/c/VulkanSDK/1.4.363.0/Lib")
if(NOT VULKAN_INCLUDE_DIR OR NOT VULKAN_LIBRARY)
    message(FATAL_ERROR "Vulkan 1.4 SDK headers and loader library were not found.")
endif()

add_executable(vrijstad_cpp main.cpp Game.cpp VulkanRenderer.cpp)
target_compile_options(vrijstad_cpp PRIVATE
    -Wall -Wextra -Wpedantic -Wno-missing-field-initializers)
target_include_directories(vrijstad_cpp PRIVATE "${VULKAN_INCLUDE_DIR}")
target_link_libraries(vrijstad_cpp PRIVATE "${VULKAN_LIBRARY}" gdi32 user32)
if(MINGW)
    target_link_options(vrijstad_cpp PRIVATE -static -static-libgcc -static-libstdc++)
endif()
