# The settings app links this part too, for the names of the icons and the list of devices.
add_library(angland_device_kinds STATIC
        identify.cpp
        recent.cpp
)

target_link_libraries(angland_device_kinds
        PUBLIC angland_utils angland_platform
        PRIVATE lyricsmpris_glaze
)

target_compile_options(angland_device_kinds PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_library(angland_devices STATIC
        airpods.cpp
        devices.cpp
        jack.cpp
        system_bus.cpp
        tracker.cpp
        usb.cpp
)

target_link_libraries(angland_devices
        PUBLIC angland_device_kinds
        PRIVATE angland_sysinfo
        PkgConfig::PIPEWIRE
        PkgConfig::SYSTEMD
)

target_compile_options(angland_devices PRIVATE -Wall -Wextra -Wpedantic -Werror)
