add_library(angland_apps STATIC desktop_entries.cpp icons.cpp search.cpp usage.cpp)

target_include_directories(angland_apps PUBLIC ${PROJECT_SOURCE_DIR}/src)

target_link_libraries(angland_apps PUBLIC angland_utils)

target_compile_options(angland_apps PRIVATE -Wall -Wextra -Wpedantic -Werror)
