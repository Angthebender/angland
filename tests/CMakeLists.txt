add_executable(clock_math_test clock_math_test.cpp ${PROJECT_SOURCE_DIR}/src/app/clock_math.cpp)
target_include_directories(clock_math_test PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_compile_options(clock_math_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME clock_math COMMAND clock_math_test)
