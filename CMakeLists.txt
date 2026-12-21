cmake_minimum_required(VERSION 3.20)
project(CT_ENGINE VERSION 1.11.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# one folder for every output, whatever the configuration
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin$<0:>")

if(MSVC)
  # static runtime: the exe runs on a clean Windows and inside Winlator/GameHub without installing VC++ redistributables
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_compile_options(/utf-8 /W3 /permissive- /MP)
endif()

set(IMGUI third_party/imgui)
set(IMGUI_SOURCES
  ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp
  ${IMGUI}/backends/imgui_impl_win32.cpp ${IMGUI}/backends/imgui_impl_dx11.cpp ${IMGUI}/backends/imgui_impl_opengl2.cpp)

set(CORE_SOURCES src/xml.cpp src/cttable.cpp src/arabic.cpp src/codediff.cpp)

if(WIN32)
  add_executable(CT.ENGINE WIN32
    src/main.cpp src/render.cpp src/app.cpp src/ui.cpp src/memory.cpp src/settings.cpp src/updater.cpp src/selftest.cpp src/codewatch.cpp
    ${CORE_SOURCES} ${IMGUI_SOURCES} res/app.rc)
  target_include_directories(CT.ENGINE PRIVATE ${IMGUI})
  target_compile_definitions(CT.ENGINE PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(CT.ENGINE PRIVATE d3d11 dxgi d3dcompiler opengl32 windowscodecs winhttp version bcrypt comdlg32 shell32 ole32 user32 gdi32 dwmapi)

  add_executable(TestGame tests/TestGame/main.cpp)
  target_compile_definitions(TestGame PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

add_executable(unit_tests tests/unit_tests.cpp ${CORE_SOURCES})
