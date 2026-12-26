add_library(angland_platform STATIC
        app_info.cpp
        ipc.cpp
        screens.cpp
        timer.cpp
        wayland.cpp
        effects/compositor_effects.cpp
        effects/glass.cpp
        effects/hyprland.cpp
        effects/swayfx.cpp
        ${PROJECT_SOURCE_DIR}/third_party/wayland/wlr-layer-shell-unstable-v1-protocol.c
        ${PROJECT_SOURCE_DIR}/third_party/wayland/xdg-shell-client-protocol.c
        ${PROJECT_SOURCE_DIR}/third_party/wayland/fractional-scale-v1-protocol.c
        ${PROJECT_SOURCE_DIR}/third_party/wayland/viewporter-protocol.c
        ${PROJECT_SOURCE_DIR}/third_party/wayland/cursor-shape-v1-protocol.c
        ${PROJECT_SOURCE_DIR}/third_party/wayland/tablet-v2-protocol.c
        ${PROJECT_SOURCE_DIR}/third_party/wayland/hyprland-ctm-control-v1-protocol.c
        ${PROJECT_SOURCE_DIR}/third_party/wayland/ext-background-effect-v1-protocol.c
        ${PROJECT_SOURCE_DIR}/third_party/wayland/ext-idle-notify-v1-protocol.c
        ${PROJECT_SOURCE_DIR}/third_party/wayland/wlr-output-power-management-unstable-v1-protocol.c
)

target_include_directories(angland_platform
        PUBLIC ${PROJECT_SOURCE_DIR}/src
        ${PROJECT_SOURCE_DIR}/third_party
        PRIVATE ${PROJECT_SOURCE_DIR}/third_party/wayland
        ${WAYLAND_CLIENT_INCLUDE_DIRS}
)

target_link_libraries(angland_platform
        PUBLIC angland_utils
        PRIVATE angland_wminfo_detect ${WAYLAND_CLIENT_LIBRARIES} PkgConfig::XKBCOMMON
)

target_compile_options(angland_platform PRIVATE -Wall -Wextra -Wpedantic -Werror)
