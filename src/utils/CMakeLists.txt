add_library(angland_utils STATIC color.cpp
        page_resource.cpp
        page_resource.hpp
        run_program.cpp)

target_include_directories(angland_utils PUBLIC ${PROJECT_SOURCE_DIR}/src)

target_compile_features(angland_utils PUBLIC cxx_std_23)

target_link_libraries(angland_utils PUBLIC lyricsmpris_glaze)

target_compile_options(angland_utils PRIVATE -Wall -Wextra -Wpedantic -Werror)