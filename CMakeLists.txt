# CMakeLists.txt — 三角洲行动 外部透视（D3D11 + ImGui）
# 用 Visual Studio 打开本目录，或用 cmake 命令行构建均可。
cmake_minimum_required(VERSION 3.20)
project(DeltaForceESP LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------- ImGui（优先用本地 external/imgui，否则自动拉取） ----------
set(IMGUI_LOCAL "${CMAKE_CURRENT_SOURCE_DIR}/external/imgui")
if(EXISTS "${IMGUI_LOCAL}/imgui.h")
    message(STATUS "Using local ImGui at external/imgui")
    set(IMGUI_SRC_DIR "${IMGUI_LOCAL}")
else()
    message(STATUS "Fetching Dear ImGui via FetchContent (needs network)")
    include(FetchContent)
    FetchContent_Declare(
        imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG        v1.90.1
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(imgui)
    set(IMGUI_SRC_DIR "${imgui_SOURCE_DIR}")
endif()

# ImGui 源文件（核心 + DX11/Win32 后端）
set(IMGUI_SOURCES
    "${IMGUI_SRC_DIR}/imgui.cpp"
    "${IMGUI_SRC_DIR}/imgui_demo.cpp"
    "${IMGUI_SRC_DIR}/imgui_draw.cpp"
    "${IMGUI_SRC_DIR}/imgui_tables.cpp"
    "${IMGUI_SRC_DIR}/imgui_widgets.cpp"
    "${IMGUI_SRC_DIR}/backends/imgui_impl_win32.cpp"
    "${IMGUI_SRC_DIR}/backends/imgui_impl_dx11.cpp"
)

# ---------- 主程序 ----------
add_executable(DeltaForceESP
    src/main.cpp
    ${IMGUI_SOURCES}
)

target_include_directories(DeltaForceESP PRIVATE
    src
    "${IMGUI_SRC_DIR}"
    "${IMGUI_SRC_DIR}/backends"
)

# Windows 系统库
target_link_libraries(DeltaForceESP PRIVATE
    d3d11 dxgi dwmapi shlwapi
)

# 控制台（方便看日志）；想要无窗口可改 WIN32
set_target_properties(DeltaForceESP PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# 构建后自动拷贝 offsets.ini 到输出目录
add_custom_command(TARGET DeltaForceESP POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/config"
        "${CMAKE_BINARY_DIR}/bin/config"
)