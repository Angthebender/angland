# Also used by the settings app and the tests.
add_library(angland_plugins STATIC
        manifest.cpp
        runner.cpp
)

target_link_libraries(angland_plugins
        PUBLIC angland_utils
        PRIVATE angland_config lyricsmpris_glaze
)

target_compile_options(angland_plugins PRIVATE -Wall -Wextra -Wpedantic -Werror)
