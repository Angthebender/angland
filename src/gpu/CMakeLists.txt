# Code shared by both graphics backends.
add_library(angland_gpu_common STATIC
        driver_memory.cpp
        driver_probe.cpp
        gpu_select.cpp
)

target_compile_definitions(angland_gpu_common PRIVATE
        ANGLAND_EXE_GLES="${ANGLAND_EXE_GLES}"
        ANGLAND_EXE_VULKAN="${ANGLAND_EXE_VULKAN}"
)

target_include_directories(angland_gpu_common PUBLIC
        ${PROJECT_SOURCE_DIR}/src
        ${PROJECT_SOURCE_DIR}/third_party
)

target_include_directories(angland_gpu_common PRIVATE ${WAYLAND_CLIENT_INCLUDE_DIRS})

target_link_libraries(angland_gpu_common PUBLIC angland_utils)

target_compile_options(angland_gpu_common PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_library(angland_gpu_gles OBJECT
        egl_vendor.cpp
        gpu_surface_egl.cpp
        ${PROJECT_SOURCE_DIR}/src/graphics/sokol_impl.cpp
)
target_compile_definitions(angland_gpu_gles PRIVATE SOKOL_GLES3)
target_include_directories(angland_gpu_gles PRIVATE ${WAYLAND_CLIENT_INCLUDE_DIRS} ${WAYLAND_EGL_INCLUDE_DIRS})
target_link_libraries(angland_gpu_gles PUBLIC
        angland_gpu_common
        angland_platform
        ${WAYLAND_CLIENT_LIBRARIES}
        ${WAYLAND_EGL_LIBRARIES}
        OpenGL::GLES3
        OpenGL::EGL
)
target_compile_options(angland_gpu_gles PRIVATE -Wall -Wextra -Wpedantic -Werror)

if(ANGLAND_BUILD_VULKAN)
    add_library(angland_gpu_vulkan OBJECT
            gpu_surface_vulkan.cpp
            ${PROJECT_SOURCE_DIR}/src/graphics/sokol_impl.cpp
    )
    target_compile_definitions(angland_gpu_vulkan PRIVATE SOKOL_VULKAN)
    target_include_directories(angland_gpu_vulkan PRIVATE ${WAYLAND_CLIENT_INCLUDE_DIRS})
    target_link_libraries(angland_gpu_vulkan PUBLIC
            angland_gpu_common
            angland_platform
            ${WAYLAND_CLIENT_LIBRARIES}
            Vulkan::Vulkan
    )
    target_compile_options(angland_gpu_vulkan PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
