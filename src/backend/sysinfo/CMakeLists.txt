add_library(angland_sysinfo STATIC
        audio.cpp
        backlight.cpp
        chime.cpp
        pipewire.cpp
        power.cpp
        processes.cpp
        spectrum.cpp
        sysinfo.cpp
        usage.cpp
)

target_link_libraries(angland_sysinfo
        PUBLIC angland_utils
        PRIVATE angland_platform
        PkgConfig::PIPEWIRE
        PkgConfig::SYSTEMD
)

target_compile_options(angland_sysinfo PRIVATE -Wall -Wextra -Wpedantic -Werror)

if(ANGLAND_WITH_UPOWER)
    target_sources(angland_sysinfo PRIVATE upower.cpp)
    target_compile_definitions(angland_sysinfo PRIVATE ANGLAND_HAS_UPOWER)
endif()
