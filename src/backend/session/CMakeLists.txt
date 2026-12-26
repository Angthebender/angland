add_library(angland_session STATIC session.cpp)

target_include_directories(angland_session PUBLIC ${PROJECT_SOURCE_DIR}/src)

target_link_libraries(angland_session PUBLIC angland_utils PkgConfig::SYSTEMD)

target_compile_options(angland_session PRIVATE -Wall -Wextra -Wpedantic -Werror)
