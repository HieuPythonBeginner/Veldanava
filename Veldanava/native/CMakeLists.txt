# Biên dịch native (x86-64 Linux): sinh ELF trực tiếp, không cần assembler/linker ngoài.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    add_library(Vel_Native INTERFACE)
    target_include_directories(Vel_Native INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)

    add_executable(vel_native_demo tools/native_demo.cpp)
    target_link_libraries(vel_native_demo PRIVATE Vel_Native)
    set_target_properties(vel_native_demo PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
    add_test(NAME native_hello COMMAND vel_native_demo ${CMAKE_BINARY_DIR}/tests/native_hello_bin)
endif()
