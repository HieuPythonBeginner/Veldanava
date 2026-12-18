cmake_minimum_required(VERSION 3.16)
project(Veldanava VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Cross-platform CRT / library linkage fix.
#
# Default: STATIC linking for True_Dragon_Core. This avoids:
#   - Windows CRT/runtime mismatch between EXE and DLL (cerr/file output "vanishing")
#   - Symbol visibility issues on Linux/macOS
#   - The need to ship a .dll/.so/.dylib alongside the executable
#
# Set VEL_SHARED_CORE=ON if you need a shared library (faster incremental link
# during core-heavy development, at the cost of the above concerns).
option(VEL_SHARED_CORE "Build True_Dragon_Core as a shared library" OFF)

if(VEL_SHARED_CORE)
    set(BUILD_SHARED_LIBS ON)
else()
    set(BUILD_SHARED_LIBS OFF)
endif()

# On Windows with MinGW, make sure CRT linkage is consistent between the
# static/shared lib and the executables. This prevents the classic
# "DLL has its own FILE* / cerr buffer separate from the EXE" bug.
if(WIN32 AND VEL_SHARED_CORE)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
    set(CMAKE_CXX_VISIBILITY_PRESET hidden)
    set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
endif()

enable_testing()

add_subdirectory(Veldanava/compiler)
add_subdirectory(Veldanava/math)
add_subdirectory(Veldanava/native)

add_executable(veldanc Veldanava/compiler/src/main.cpp)
target_link_libraries(veldanc PRIVATE True_Dragon_Core)

add_executable(velandavac ${CMAKE_SOURCE_DIR}/velandavac.cpp)
target_include_directories(velandavac PRIVATE ${CMAKE_SOURCE_DIR})

add_executable(running_true_dragon_core ${CMAKE_SOURCE_DIR}/velandavac.cpp)
target_include_directories(running_true_dragon_core PRIVATE ${CMAKE_SOURCE_DIR})

add_executable(velrun ${CMAKE_SOURCE_DIR}/velandavac.cpp)
target_include_directories(velrun PRIVATE ${CMAKE_SOURCE_DIR})

# When the core is built as a shared library, copy the resulting artifact
# next to each executable that links against it. Without this on Windows
# the executables would load a stale/older copy from PATH or the build dir.
if(VEL_SHARED_CORE AND WIN32)
    add_custom_command(TARGET veldanc POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:True_Dragon_Core>
            $<TARGET_FILE_DIR:veldanc>
        VERBATIM
    )
    add_custom_command(TARGET velandavac POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:True_Dragon_Core>
            $<TARGET_FILE_DIR:velandavac>
        VERBATIM
    )
    add_custom_command(TARGET velrun POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:True_Dragon_Core>
            $<TARGET_FILE_DIR:velrun>
        VERBATIM
    )
endif()

# Veldora đang đóng băng tạm thời: mặc định KHÔNG build và KHÔNG chạy test của nó.
# Bật lại bằng: cmake -DVEL_BUILD_VELDORA=ON ...
option(VEL_BUILD_VELDORA "Build Veldora (đang đóng băng tạm thời)" OFF)
if(VEL_BUILD_VELDORA)
    add_subdirectory(Veldora)
endif()
add_subdirectory(Velzard)
add_subdirectory(Velgrynd)

# ---- Kiểm thử ----------------------------------------------------------------
# vm_unit_tests: đơn vị cho runtime VM (Initialize_Heaven, heap, Option/Result, FFI).
add_executable(vm_unit_tests Veldanava/compiler/tests/vm_unit_tests.cpp)
target_link_libraries(vm_unit_tests PRIVATE True_Dragon_Core)
set_target_properties(vm_unit_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
add_test(NAME vm_unit_tests COMMAND vm_unit_tests)

# veldanava_suite: chạy toàn bộ tests/positive và tests/negative bằng veldanc vừa build.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME veldanava_suite
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_runner.py
             WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(veldanava_suite PROPERTIES
                         ENVIRONMENT "VELDANC=$<TARGET_FILE:veldanc>")

    # native_suite: biên dịch sang ELF x86-64 rồi chạy (chỉ Linux x86-64; tự bỏ qua nơi khác).
    add_test(NAME native_suite
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/native_test.py
             WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(native_suite PROPERTIES
                         ENVIRONMENT "VELDANC=$<TARGET_FILE:veldanc>")

    # ownership_suite: lỗi quyền sở hữu con trỏ heap phải bị từ chối khi biên dịch.
    add_test(NAME ownership_suite
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/ownership_test.py
             WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(ownership_suite PROPERTIES
                         ENVIRONMENT "VELDANC=$<TARGET_FILE:veldanc>")

    # selfhost_lexer_suite: lexer viết bằng Veldanava (biên dịch native) phải khớp lexer C++ trên mọi tệp .veldanava.
    add_test(NAME selfhost_lexer_suite
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/selfhost/lexer/check.py
             WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(selfhost_lexer_suite PROPERTIES
                         ENVIRONMENT "VELDANC=$<TARGET_FILE:veldanc>")

    # selfhost_parser_suite: parser viết bằng Veldanava (biên dịch native) phải khớp parser C++ (cây AST và mã lỗi Sanction).
    add_test(NAME selfhost_parser_suite
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/selfhost/parser/check.py
             WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(selfhost_parser_suite PROPERTIES
                         ENVIRONMENT "VELDANC=$<TARGET_FILE:veldanc>")

    # veldora_suite: chỉ khi Veldora được bật (đang đóng băng).
    if(VEL_BUILD_VELDORA)
        add_test(NAME veldora_suite
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/veldora_test.py)
        set_tests_properties(veldora_suite PROPERTIES
                             ENVIRONMENT "VELDORA=$<TARGET_FILE:Veldora>")
    endif()
endif()

install(TARGETS veldanc running_true_dragon_core velrun
    RUNTIME DESTINATION bin
)
