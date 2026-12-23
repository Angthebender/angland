option(ANGLAND_WITH_KWIN "Read KWin virtual desktops over D-Bus" ON)

# Compositor detection and the support probe, without any backend: the settings app links only this.
add_library(angland_wminfo_detect STATIC
        detect.cpp
        probe.cpp
)

target_include_directories(angland_wminfo_detect
        PUBLIC ${PROJECT_SOURCE_DIR}/src
        PRIVATE ${WAYLAND_CLIENT_INCLUDE_DIRS}
)

target_link_libraries(angland_wminfo_detect
        PUBLIC angland_utils
        PRIVATE ${WAYLAND_CLIENT_LIBRARIES}
)

target_compile_options(angland_wminfo_detect PRIVATE -Wall -Wextra -Wpedantic -Werror)

if(ANGLAND_WITH_KWIN)
    target_compile_definitions(angland_wminfo_detect PRIVATE ANGLAND_HAS_KWIN)
endif()

add_library(angland_wminfo STATIC
        capture.cpp
        detail.cpp
        ext_workspace.cpp
        hyprland.cpp
        niri.cpp
        sway.cpp
        wminfo.cpp
        ${PROJECT_SOURCE_DIR}/third_party/wayland/ext-foreign-toplevel-list-v1-protocol.c
        ${PROJECT_SOURCE_DIR}/third_party/wayland/ext-image-capture-source-v1-protocol.c
        ${PROJECT_SOURCE_DIR}/third_party/wayland/ext-image-copy-capture-v1-protocol.c
        ${PROJECT_SOURCE_DIR}/third_party/wayland/ext-workspace-v1-protocol.c
        ${PROJECT_SOURCE_DIR}/third_party/wayland/xdg-output-unstable-v1-protocol.c
)

target_include_directories(angland_wminfo
        PUBLIC ${PROJECT_SOURCE_DIR}/src
        PRIVATE ${PROJECT_SOURCE_DIR}/third_party/wayland
        ${WAYLAND_CLIENT_INCLUDE_DIRS}
)

target_link_libraries(angland_wminfo
        PUBLIC angland_utils angland_wminfo_detect
        PRIVATE angland_platform ${WAYLAND_CLIENT_LIBRARIES}
)

target_compile_options(angland_wminfo PRIVATE -Wall -Wextra -Wpedantic -Werror)

if(ANGLAND_WITH_KWIN)
    target_sources(angland_wminfo PRIVATE kwin.cpp)
    target_compile_definitions(angland_wminfo PRIVATE ANGLAND_HAS_KWIN)
    target_link_libraries(angland_wminfo PRIVATE PkgConfig::SYSTEMD)
endif()
