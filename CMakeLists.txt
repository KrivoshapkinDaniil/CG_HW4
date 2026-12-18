cmake_minimum_required(VERSION 3.20)
project(CG2026_HW4 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(SOURCES
    src/main.cpp
    src/Window.cpp
    src/Window.h
    src/InputDevice.cpp
    src/InputDevice.h
    src/Keys.h
    src/Delegates.cpp
    src/Delegates.h
    src/Timer.cpp
    src/Timer.h
    src/UploadBuffer.h
    src/DX12Renderer.cpp
    src/DX12Renderer.h
    src/ObjLoader.cpp
    src/ObjLoader.h
    src/TextureLoader.cpp
    src/TextureLoader.h
    third_party/SimpleMath/SimpleMath.cpp
    third_party/SimpleMath/SimpleMath.h
)

add_executable(CG2026_HW4 WIN32 ${SOURCES})

target_include_directories(CG2026_HW4 PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

target_compile_definitions(CG2026_HW4 PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

target_link_libraries(CG2026_HW4 PRIVATE
    d3d12
    dxgi
    d3dcompiler
    dxguid
    windowscodecs
    ole32
)

# Copy shaders and models next to the executable after build
add_custom_command(TARGET CG2026_HW4 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
        "$<TARGET_FILE_DIR:CG2026_HW4>/shaders"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/models"
        "$<TARGET_FILE_DIR:CG2026_HW4>/models"
)
