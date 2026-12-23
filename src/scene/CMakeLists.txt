add_library(angland_scene STATIC
        animation.cpp
        context.cpp
        input.cpp
        layout.cpp
)

target_link_libraries(angland_scene
        PUBLIC angland_utils
        angland_gfx
)

target_compile_options(angland_scene PRIVATE -Wall -Wextra -Wpedantic -Werror)