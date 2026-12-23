add_library(angland_privacy STATIC
        camera.cpp
        detect.cpp
        pipewire.cpp
        privacy.cpp
)

target_link_libraries(angland_privacy
        PUBLIC angland_utils
        PRIVATE angland_platform
        angland_sysinfo
        PkgConfig::PIPEWIRE
)

target_compile_options(angland_privacy PRIVATE -Wall -Wextra -Wpedantic -Werror)

if(ANGLAND_BUILD_TESTS)
    add_executable(privacy_test privacy_test.cpp)
    target_link_libraries(privacy_test PRIVATE angland_privacy angland_platform)
    target_compile_options(privacy_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME privacy COMMAND privacy_test)
endif()
