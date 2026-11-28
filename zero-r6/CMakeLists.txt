cmake_minimum_required(VERSION 3.20)
project(solar_r6 LANGUAGES CXX)

# ================================================================
#  solar — R6S DMA cheat
#  Build with Visual Studio 2022 (x64 Release) on the DMA PC.
#
#  Dependencies (place alongside this file or set vars below):
#    dependencies/imgui/         — Dear ImGui source + backends
#    dependencies/dmalib/        — MemProcFS headers (vmmdll.h, etc.)
#    dependencies/math/          — math.hpp (vector2/3/matrix4)
#    dependencies/memory/        — memory.hpp (c_driver wrapper)
#    dependencies/json/          — nlohmann/json.hpp
#    dependencies/obfuscation/   — obf.hpp (compile-time XOR strings)
#
#  Runtime DLLs (not in repo — DLL resolver finds them automatically):
#    vmm.dll  leechcore.dll  FTD3XX.dll
# ================================================================

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ----------------------------------------------------------------
# Source files
# ----------------------------------------------------------------
set(SOURCES
    main.cpp
    render/overlay.cpp
)

set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/imgui)
set(IMGUI_SOURCES
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/imgui_impl_win32.cpp
    ${IMGUI_DIR}/imgui_impl_dx11.cpp
)

# ----------------------------------------------------------------
# Target
# ----------------------------------------------------------------
add_executable(solar_r6 WIN32
    ${SOURCES}
    ${IMGUI_SOURCES}
)

# ----------------------------------------------------------------
# Include paths
# ----------------------------------------------------------------
target_include_directories(solar_r6 PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/dependencies
    ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/imgui
    ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/dmalib
    ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/math
    ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/memory
    ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/json
    ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/obfuscation
)

# ----------------------------------------------------------------
# Compiler flags
# ----------------------------------------------------------------
target_compile_definitions(solar_r6 PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
    # Release: strip RTTI, enable optimisations
    $<$<CONFIG:Release>:NDEBUG>
)

if(MSVC)
    target_compile_options(solar_r6 PRIVATE
        /W3
        /MP                 # parallel build
        /Zi                 # PDB in Debug
        /EHsc
        $<$<CONFIG:Release>:/O2 /Ob2 /GL /GR->
        $<$<CONFIG:Debug>:/Od /RTC1>
    )
    target_link_options(solar_r6 PRIVATE
        $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF>
    )
endif()

# ----------------------------------------------------------------
# System libraries
# ----------------------------------------------------------------
target_link_libraries(solar_r6 PRIVATE
    d3d11
    dxgi
    dwmapi
)

# ----------------------------------------------------------------
# MemProcFS import library (must be next to vmm.dll at runtime)
# Point VMM_LIB at the .lib file from the MemProcFS release package.
# ----------------------------------------------------------------
set(VMM_LIB "" CACHE FILEPATH "Path to vmm.lib (MemProcFS import library)")
if(NOT VMM_LIB STREQUAL "")
    target_link_libraries(solar_r6 PRIVATE ${VMM_LIB})
else()
    message(WARNING
        "[solar] VMM_LIB not set — link manually or add vmm.lib to linker inputs.\n"
        "  cmake -DVMM_LIB=/path/to/vmm.lib ..")
endif()

# ----------------------------------------------------------------
# Output name
# ----------------------------------------------------------------
set_target_properties(solar_r6 PROPERTIES
    OUTPUT_NAME "solar_r6"
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)
