add_library(angland_notifications STATIC
        message.cpp
        server.cpp
)

target_link_libraries(angland_notifications
        PUBLIC angland_utils
        PRIVATE PkgConfig::SYSTEMD
)

target_compile_options(angland_notifications PRIVATE -Wall -Wextra -Wpedantic -Werror)
