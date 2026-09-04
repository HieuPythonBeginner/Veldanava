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

add_subdirectory(Veldanava/compiler)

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

add_subdirectory(Veldora)
add_subdirectory(Velzard)
add_subdirectory(Velgrynd)

install(TARGETS veldanc running_true_dragon_core velrun
    RUNTIME DESTINATION bin
)
