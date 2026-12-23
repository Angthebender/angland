# The settings app links this too: it reads the same config entries and the same list of binds.
add_library(angland_shortcuts STATIC
        shortcut.cpp
        shortcuts.cpp
)

target_link_libraries(angland_shortcuts
        PUBLIC angland_config
        PRIVATE angland_platform angland_wminfo_detect PkgConfig::XKBCOMMON
)

target_compile_options(angland_shortcuts PRIVATE -Wall -Wextra -Wpedantic -Werror)
