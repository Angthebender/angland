add_library(angland_bluetooth STATIC
        bluetooth.cpp
)

target_link_libraries(angland_bluetooth
        PUBLIC angland_utils angland_platform
        PRIVATE PkgConfig::SYSTEMD
)

target_compile_options(angland_bluetooth PRIVATE -Wall -Wextra -Wpedantic -Werror)
