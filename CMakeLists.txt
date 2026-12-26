cmake_minimum_required(VERSION 3.25)

project(Angland VERSION 1.0 LANGUAGES C CXX)

include(GNUInstallDirs)
set(ANGLAND_INSTALL_RESOURCE_DIR "${CMAKE_INSTALL_FULL_DATADIR}/angland")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(ANGLAND_BUILD_SETTINGS "Build the Qt Quick settings app" ON)
option(ANGLAND_SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(ANGLAND_BUILD_TESTS "Build the unit tests; run them with ctest" OFF)
option(ANGLAND_WITH_UPOWER "Read battery state from UPower, polling sysfs only when it is unavailable" ON)
if(ANGLAND_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
    add_link_options(-fsanitize=address,undefined)
endif()

find_package(PkgConfig REQUIRED)

option(ANGLAND_BUILD_VULKAN "Also build angland-vulkan, which angland switches to on AMD and Intel GPUs" ON)

# sokol_gfx compiles one graphics API per binary, so each backend is its own executable.
set(ANGLAND_EXE_GLES angland)
set(ANGLAND_EXE_VULKAN angland-vulkan)

pkg_check_modules(WAYLAND_CLIENT REQUIRED wayland-client)
pkg_check_modules(HARFBUZZ REQUIRED harfbuzz)
pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)
pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
pkg_check_modules(XKBCOMMON REQUIRED IMPORTED_TARGET xkbcommon>=1.8)
pkg_check_modules(SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)

find_package(Freetype REQUIRED)

set(ANGLAND_SHADER_HEADER ${CMAKE_SOURCE_DIR}/src/graphics/shaders/basic.glsl.h)
find_program(SOKOL_SHDC sokol-shdc)
if(SOKOL_SHDC)
    add_custom_target(shaders
            COMMAND ${SOKOL_SHDC} -i src/graphics/shaders/basic.glsl -o src/graphics/shaders/basic.glsl.h -l glsl300es:spirv_vk
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
            COMMENT "Regenerating shader header with sokol-shdc")
endif()

pkg_check_modules(WAYLAND_EGL REQUIRED wayland-egl)
find_package(OpenGL REQUIRED COMPONENTS EGL GLES3)

if(ANGLAND_BUILD_VULKAN)
    find_package(Vulkan)
    if(NOT Vulkan_FOUND)
        message(WARNING "Vulkan not found; building only ${ANGLAND_EXE_GLES}")
        set(ANGLAND_BUILD_VULKAN OFF)
    else()
        file(STRINGS ${ANGLAND_SHADER_HEADER} ANGLAND_HAS_SPIRV REGEX "SG_BACKEND_VULKAN")
        if(NOT ANGLAND_HAS_SPIRV)
            message(FATAL_ERROR "${ANGLAND_SHADER_HEADER} has no SPIR-V shaders. Install sokol-shdc and run "
                    "`cmake --build <build-dir> --target shaders`, or configure with -DANGLAND_BUILD_VULKAN=OFF")
        endif()
    endif()
endif()
message(STATUS "Vulkan executable: ${ANGLAND_BUILD_VULKAN}")

if(ANGLAND_BUILD_TESTS)
    enable_testing()
endif()

add_subdirectory(src/lyricsmpris)
add_subdirectory(src/utils)
add_subdirectory(src/config)
add_subdirectory(src/backend)
add_subdirectory(src/backend/wminfo)
add_subdirectory(src/backend/shortcuts)
add_subdirectory(src/gpu)
add_subdirectory(src/graphics)
add_subdirectory(src/scene)
add_subdirectory(src/backend/sysinfo)
add_subdirectory(src/backend/wifi)
add_subdirectory(src/backend/bluetooth)
add_subdirectory(src/backend/privacy)
add_subdirectory(src/backend/calendar)
add_subdirectory(src/backend/weather)
add_subdirectory(src/backend/plugins)
add_subdirectory(src/backend/devices)
add_subdirectory(src/backend/notifications)
add_subdirectory(src/backend/session)
add_subdirectory(src/backend/apps)

if(ANGLAND_BUILD_SETTINGS)
    add_subdirectory(settings)
endif()

set(SRC
        src/app/API.cpp
        src/app/main_loop.cpp
        src/app/control.cpp
        src/app/calculator.cpp
        src/app/launcher.cpp
        src/app/clock_math.cpp
        src/app/clock_tools.cpp
        src/app/calendars.cpp
        src/app/weather.cpp
        src/app/wallpapers.cpp
        src/app/attention.cpp
        src/app/fullscreen.cpp
        src/app/modes.cpp
        src/app/island.cpp
        src/app/activity.cpp
        src/app/card.cpp
        src/app/plugins.cpp
        src/app/idle_pills.cpp
        src/app/inbox.cpp
        src/app/views/activity_view.cpp
        src/app/views/apps_view.cpp
        src/app/views/inbox_view.cpp
        src/app/views/plugin_items.cpp
        src/app/drop.cpp
        src/app/drop_motion.cpp
        src/app/settings.cpp
        src/app/views/clock_view.cpp
        src/app/views/swipe_view.cpp
        src/app/views/status_items.cpp
        src/app/views/timer_view.cpp
        src/app/views/timer_ball.cpp
        src/app/views/digits.cpp
        src/app/views/calendar_view.cpp
        src/app/views/day_list.cpp
        src/app/views/event_editor.cpp
        src/app/views/event_editor.hpp
        src/app/views/device_view.cpp
        src/app/views/notification_view.cpp
        src/app/views/power_view.cpp
        src/app/views/weather_view.cpp
        src/app/views/wallpaper_view.cpp
        src/app/views/tools_view.cpp
        src/app/views/mask.cpp
        src/app/views/music_parts.cpp
        src/app/views/widgets.cpp
        src/app/views/text_field.cpp
        src/app/views/text_field.hpp
        src/music/spotify_bridge.cpp
        src/command/command.cpp
        src/app/state_manager.cpp
        src/app/views/music_player.cpp
        src/app/views/sysinfo.cpp
        src/music/media.cpp
        src/app/views/custom_view.cpp
        src/app/views/panel.cpp
        src/app/views/slider.cpp
        src/app/views/control_center.cpp
        src/app/views/control_center.hpp
        src/app/views/cc_wifi.cpp
        src/app/views/cc_wifi.hpp
        src/app/views/cc_bt.cpp
        src/app/views/levels.cpp
        src/app/views/row_list.cpp
        src/app/views/sound_view.cpp
        src/app/views/cc_bt.hpp
)

add_library(angland_app STATIC ${SRC})

target_compile_definitions(angland_app PRIVATE ANGLAND_RESOURCE_DIR="${ANGLAND_INSTALL_RESOURCE_DIR}")

target_include_directories(angland_app PRIVATE
        src/
        third_party/
        third_party/wayland/
        ${WAYLAND_CLIENT_INCLUDE_DIRS}
        ${HARFBUZZ_INCLUDE_DIRS}
)

target_link_libraries(angland_app PUBLIC
        ${WAYLAND_CLIENT_LIBRARIES}
        ${HARFBUZZ_LIBRARIES}
        PkgConfig::FONTCONFIG
        Freetype::Freetype
        lyricsmpris_glaze
        LyricsMpris::LyricsMpris
        angland_utils
        angland_config
        angland_platform
        angland_wminfo
        angland_shortcuts
        angland_gpu_common
        angland_gfx
        angland_scene
        angland_sysinfo
        angland_wifi
        angland_bluetooth
        angland_privacy
        angland_calendar
        angland_weather
        angland_plugins
        angland_devices
        angland_notifications
        angland_session
        angland_apps
)

target_compile_options(angland_app PRIVATE
        -Wall -Wextra -Wpedantic -Werror
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-deprecated-enum-enum-conversion>
        -Wno-unused-but-set-variable
)

function(angland_add_executable name gpu_library)
    add_executable(${name} src/app/main.cpp)
    target_include_directories(${name} PRIVATE src/ third_party/)
    target_link_libraries(${name} PRIVATE ${gpu_library} angland_app)
    target_compile_options(${name} PRIVATE -Wall -Wextra -Wpedantic -Werror)
endfunction()

angland_add_executable(${ANGLAND_EXE_GLES} angland_gpu_gles)
if(ANGLAND_BUILD_VULKAN)
    angland_add_executable(${ANGLAND_EXE_VULKAN} angland_gpu_vulkan)
endif()

enable_testing()
add_executable(month_test tests/month_test.cpp)
target_include_directories(month_test PRIVATE src/)
add_test(NAME month COMMAND month_test)
add_executable(clock_math_test tests/clock_math_test.cpp src/app/clock_math.cpp)
target_include_directories(clock_math_test PRIVATE src/)
add_test(NAME clock_math COMMAND clock_math_test)
add_executable(calculator_test tests/calculator_test.cpp src/app/calculator.cpp)
target_include_directories(calculator_test PRIVATE src/)
target_compile_options(calculator_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME calculator COMMAND calculator_test)
add_executable(apps_test tests/apps_test.cpp)
target_link_libraries(apps_test PRIVATE angland_apps)
target_compile_options(apps_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME apps COMMAND apps_test)
add_executable(liquid_test tests/liquid_test.cpp src/app/drop_motion.cpp)
target_include_directories(liquid_test PRIVATE src/)
add_test(NAME liquid COMMAND liquid_test)
add_executable(shortcuts_test tests/shortcuts_test.cpp)
target_link_libraries(shortcuts_test PRIVATE angland_shortcuts)
target_compile_options(shortcuts_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME shortcuts COMMAND shortcuts_test)
foreach(name calendar_ics calendar_feed)
    add_executable(${name}_test tests/${name}_test.cpp)
    target_link_libraries(${name}_test PRIVATE angland_calendar)
    target_compile_options(${name}_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME ${name} COMMAND ${name}_test)
endforeach()
add_executable(weather_test tests/weather_test.cpp)
target_link_libraries(weather_test PRIVATE angland_weather)
target_compile_options(weather_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_compile_definitions(weather_test PRIVATE WEATHER_ICONS="${CMAKE_SOURCE_DIR}/resource/weather-icons")
add_test(NAME weather COMMAND weather_test)
add_executable(devices_test tests/devices_test.cpp)
target_link_libraries(devices_test PRIVATE angland_devices)
target_compile_options(devices_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_compile_definitions(devices_test PRIVATE RESOURCES="${CMAKE_SOURCE_DIR}/resource")
add_test(NAME devices COMMAND devices_test)
add_executable(notifications_test tests/notifications_test.cpp)
target_link_libraries(notifications_test PRIVATE angland_notifications)
target_compile_options(notifications_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME notifications COMMAND notifications_test)
add_executable(position_test tests/position_test.cpp)
target_link_libraries(position_test PRIVATE LyricsMpris::LyricsMpris PkgConfig::SYSTEMD)
target_compile_options(position_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME position COMMAND position_test)
add_executable(worker_test tests/worker_test.cpp)
target_link_libraries(worker_test PRIVATE angland_utils)
target_compile_options(worker_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME worker COMMAND worker_test)
add_executable(config_test tests/config_test.cpp)
target_link_libraries(config_test PRIVATE angland_config)
target_compile_options(config_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME config COMMAND config_test)
add_executable(audio_test tests/audio_test.cpp)
target_link_libraries(audio_test PRIVATE angland_sysinfo)
target_compile_options(audio_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME audio COMMAND audio_test)
add_executable(image_test tests/image_test.cpp)
target_link_libraries(image_test PRIVATE angland_gfx angland_gpu_gles)
target_compile_options(image_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME image COMMAND image_test)
add_executable(processes_test tests/processes_test.cpp)
target_link_libraries(processes_test PRIVATE angland_sysinfo)
target_compile_options(processes_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME processes COMMAND processes_test)
add_executable(own_events_test tests/own_events_test.cpp)
target_link_libraries(own_events_test PRIVATE angland_calendar)
target_compile_options(own_events_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME own_events COMMAND own_events_test)
add_executable(wifi_test tests/wifi_test.cpp)
target_link_libraries(wifi_test PRIVATE angland_wifi)
target_compile_options(wifi_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME wifi COMMAND wifi_test)
add_executable(plugins_test tests/plugins_test.cpp)
target_link_libraries(plugins_test PRIVATE angland_plugins)
target_compile_options(plugins_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME plugins COMMAND plugins_test)
add_executable(glass_test tests/glass_test.cpp)
target_link_libraries(glass_test PRIVATE angland_platform)
target_compile_options(glass_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME glass COMMAND glass_test)

install(TARGETS ${ANGLAND_EXE_GLES} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(ANGLAND_BUILD_VULKAN)
    install(TARGETS ${ANGLAND_EXE_VULKAN} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

install(DIRECTORY resource/ DESTINATION ${CMAKE_INSTALL_DATADIR}/angland)
install(DIRECTORY plugins DESTINATION ${CMAKE_INSTALL_DATADIR}/angland USE_SOURCE_PERMISSIONS)
install(FILES integrations/spicetify/angland.js DESTINATION ${CMAKE_INSTALL_DATADIR}/angland/spicetify)
install(PROGRAMS scripts/spotify-setup.py DESTINATION ${CMAKE_INSTALL_BINDIR} RENAME angland-spotify-setup)
configure_file(angland.service.in angland.service @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/angland.service DESTINATION ${CMAKE_INSTALL_DATADIR}/systemd/user)
