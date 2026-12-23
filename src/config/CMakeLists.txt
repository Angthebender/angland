add_library(angland_config STATIC config.cpp)

target_include_directories(angland_config PUBLIC ${PROJECT_SOURCE_DIR}/src)

target_link_libraries(angland_config PUBLIC angland_utils)

target_compile_options(angland_config PRIVATE -Wall -Wextra -Wpedantic -Werror)
