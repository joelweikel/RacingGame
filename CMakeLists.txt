cmake_minimum_required(VERSION 3.24)
project(RacingGame LANGUAGES C CXX)

include(FetchContent)

set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)

FetchContent_Declare(glfw URL https://codeload.github.com/glfw/glfw/tar.gz/refs/tags/3.4)
FetchContent_Declare(glm URL https://codeload.github.com/g-truc/glm/tar.gz/refs/tags/1.0.1)
FetchContent_Declare(cgltf URL https://codeload.github.com/jkuhlmann/cgltf/tar.gz/refs/tags/v1.15)
FetchContent_Declare(nlohmann_json URL https://codeload.github.com/nlohmann/json/tar.gz/refs/tags/v3.11.3)
FetchContent_Declare(stb URL https://codeload.github.com/nothings/stb/tar.gz/6b5799bae8a1fe3792691ef4b72ae26434c3e799
    SOURCE_SUBDIR unused)
FetchContent_Declare(miniaudio URL https://codeload.github.com/mackron/miniaudio/tar.gz/refs/tags/0.11.25
    SOURCE_SUBDIR unused)
if(NOT EMSCRIPTEN)
    FetchContent_MakeAvailable(glfw)
endif()
FetchContent_MakeAvailable(glm cgltf nlohmann_json stb miniaudio)

add_executable(RacingGame
    src/main.cpp src/car.cpp src/specs.cpp src/driving.cpp src/chase_camera.cpp src/tire_simulation.cpp src/renderer.cpp src/hud.cpp src/tire_effects.cpp src/lighting.cpp
    src/audio.cpp src/engine_sound.cpp src/controls.cpp src/menu.cpp src/ui_draw.cpp src/camp.cpp
    src/grass_renderer.cpp src/camp_trees.cpp src/scenery_quality.cpp src/mmorp_zone.cpp src/lap_timer.cpp src/lap_storage.cpp)
target_compile_features(RacingGame PRIVATE cxx_std_17)
set(track_shader "${CMAKE_CURRENT_SOURCE_DIR}/src/track_surface.glsl")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${track_shader}")
file(READ "${track_shader}" track_code)
configure_file(src/track_surface.hpp.in track_surface.hpp @ONLY)
target_include_directories(RacingGame PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_include_directories(RacingGame SYSTEM PRIVATE "${cgltf_SOURCE_DIR}" "${stb_SOURCE_DIR}" "${miniaudio_SOURCE_DIR}")
target_link_libraries(RacingGame PRIVATE glm::glm nlohmann_json::nlohmann_json)
set_target_properties(RacingGame PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")

set(car_asset "${CMAKE_CURRENT_SOURCE_DIR}/assets/cars.glb")
file(GLOB gale_asset CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/gale.glb")
set(ui_assets
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/map-previews.jpg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/orange-autos.jpg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/poster-A4.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/poster-Club.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/poster-dax.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/poster-MMORP3.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/poster-President.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/dustline.jpg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Barlow-SemiBold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/BarlowCondensed-ExtraBoldItalic.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Barlow-OFL.txt"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Spectral-BoldItalic.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Spectral-OFL.txt")
set(audio_credits "${CMAKE_CURRENT_SOURCE_DIR}/assets/audio-credits.txt")
set(audio_assets
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/gale-1230.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/diesel-idle.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/gale-2977.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/gale-4438.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/gale-6040.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/gale-7252.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/tire-squeal.wav")
set(game_assets "${car_asset}" ${gale_asset} ${ui_assets} ${audio_assets} "${audio_credits}"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/mmorp-zone.glb" "${CMAKE_CURRENT_SOURCE_DIR}/assets/slim-walk.glb")
if(EMSCRIPTEN)
    set(web_shell "${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html")
    set_target_properties(RacingGame PROPERTIES OUTPUT_NAME index SUFFIX ".html")
    target_compile_options(RacingGame PRIVATE --use-port=contrib.glfw3 -fexceptions)
    target_link_options(RacingGame PRIVATE
        --use-port=contrib.glfw3 -fexceptions
        -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sALLOW_MEMORY_GROWTH=1
        "SHELL:--shell-file \"${web_shell}\"")
    foreach(asset IN LISTS game_assets)
        get_filename_component(asset_name "${asset}" NAME)
        target_link_options(RacingGame PRIVATE "SHELL:--preload-file \"${asset}@/assets/${asset_name}\"")
    endforeach()
    set_property(TARGET RacingGame APPEND PROPERTY LINK_DEPENDS "${web_shell}" ${game_assets})
    add_custom_command(TARGET RacingGame POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${audio_credits}" "$<TARGET_FILE_DIR:RacingGame>/audio-credits.txt"
        VERBATIM)
    return()
endif()

target_include_directories(RacingGame SYSTEM PRIVATE "${glfw_SOURCE_DIR}/deps")
target_link_libraries(RacingGame PRIVATE glfw)
if(WIN32)
    target_link_libraries(RacingGame PRIVATE dxgi)
    option(RACING_DXR "Build the Windows DXR renderer when DXC is available" ON)
    if(RACING_DXR)
        cmake_host_system_information(RESULT windows_kits QUERY
            WINDOWS_REGISTRY "HKLM/SOFTWARE/Microsoft/Windows Kits/Installed Roots" VALUE "KitsRoot10")
        file(GLOB dxc_hints LIST_DIRECTORIES true "${windows_kits}/bin/10.*/x64")
        list(SORT dxc_hints COMPARE NATURAL ORDER DESCENDING)
        find_program(RACING_DXC NAMES dxc HINTS ${dxc_hints})
        if(RACING_DXC)
            set(path_shader "${CMAKE_CURRENT_SOURCE_DIR}/src/path_tracing.hlsl")
            foreach(pass IN ITEMS Trace Reproject Filter Resolve)
                set(bytecode "${CMAKE_CURRENT_BINARY_DIR}/path_${pass}.h")
                add_custom_command(OUTPUT "${bytecode}"
                    COMMAND "${RACING_DXC}" -T cs_6_6 -E ${pass} -HV 2021 -WX
                        -Fh "${bytecode}" -Vn path${pass} "${path_shader}"
                    DEPENDS "${path_shader}" "${track_shader}" VERBATIM)
                target_sources(RacingGame PRIVATE "${bytecode}")
            endforeach()
            target_sources(RacingGame PRIVATE src/path_tracing.cpp)
            target_include_directories(RacingGame PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
            target_compile_definitions(RacingGame PRIVATE RACING_DXR=1)
            target_link_libraries(RacingGame PRIVATE d3d12)
        else()
            message(STATUS "DXC was not found. The Windows build will use raster rendering.")
        endif()
    endif()
endif()
if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(RacingGame PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
endif()
set(asset_output "${CMAKE_BINARY_DIR}/bin/$<CONFIG>/assets")
add_custom_target(racing_assets
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${asset_output}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${game_assets} "${asset_output}"
    DEPENDS ${game_assets}
    VERBATIM)
add_dependencies(RacingGame racing_assets)

enable_testing()
add_test(NAME native_smoke COMMAND RacingGame --smoke-test)
add_test(NAME camp_smoke COMMAND RacingGame --smoke-test --camp)
add_test(NAME mmorp_zone_smoke COMMAND RacingGame --smoke-test --mmorp-zone)
if(gale_asset)
    add_test(NAME gale_smoke COMMAND RacingGame --smoke-test --gale)
    add_test(NAME slim_cruiser_smoke COMMAND RacingGame --smoke-test --slim-cruiser)
    add_test(NAME maelstrom_smoke COMMAND RacingGame --smoke-test --maelstrom)
endif()

if(WIN32)
    add_executable(wiiu_bake EXCLUDE_FROM_ALL wiiu/bake.cpp src/car.cpp src/specs.cpp)
    target_compile_features(wiiu_bake PRIVATE cxx_std_17)
    target_include_directories(wiiu_bake PRIVATE src "${cgltf_SOURCE_DIR}" "${stb_SOURCE_DIR}")
    target_link_libraries(wiiu_bake PRIVATE glm::glm nlohmann_json::nlohmann_json)
endif()
