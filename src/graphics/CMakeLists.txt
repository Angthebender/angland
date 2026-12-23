add_library(angland_gfx STATIC
        image.cpp
        renderer.cpp
        text.cpp
        texture.cpp
)

target_include_directories(angland_gfx
        PRIVATE ${PROJECT_SOURCE_DIR}/third_party
        ${HARFBUZZ_INCLUDE_DIRS}
)

target_link_libraries(angland_gfx
        PUBLIC angland_utils
        PRIVATE angland_platform
        ${HARFBUZZ_LIBRARIES}
        PkgConfig::FONTCONFIG
        Freetype::Freetype
)

target_compile_options(angland_gfx PRIVATE -Wall -Wextra -Wpedantic -Werror)
