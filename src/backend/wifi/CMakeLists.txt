option(ANGLAND_WITH_IWD "Also drive Wi-Fi through iwd when NetworkManager is not running" ON)

add_library(angland_wifi STATIC
        detail.cpp
        nm.cpp
        portal.cpp
        wifi.cpp
)

target_link_libraries(angland_wifi
        PUBLIC angland_utils angland_platform
        PRIVATE PkgConfig::SYSTEMD
)

target_compile_options(angland_wifi PRIVATE -Wall -Wextra -Wpedantic -Werror)

if(ANGLAND_WITH_IWD)
    target_sources(angland_wifi PRIVATE iwd.cpp)
    target_compile_definitions(angland_wifi PRIVATE ANGLAND_HAS_IWD)
endif()
