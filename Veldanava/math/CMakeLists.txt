# Nền toán dùng chung cho Velzard, Velgrynd, Veldora.
# Header-only (INTERFACE). Cần C++20 và GCC/Clang (dùng __int128).

add_library(Vel_Math INTERFACE)
target_include_directories(Vel_Math INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(Vel_Math INTERFACE cxx_std_20)

add_executable(vel_math_tests tests/math_tests.cpp)
target_link_libraries(vel_math_tests PRIVATE Vel_Math)
set_target_properties(vel_math_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
add_test(NAME vel_math_tests COMMAND vel_math_tests)
