# Builds the core compiler/runtime library.
#
# Library type follows the parent CMakeLists.txt option VEL_SHARED_CORE.
# Default is STATIC, which is the recommended cross-platform configuration.

add_library(True_Dragon_Core
    src/frontend/lexer/lexer.cpp
    src/frontend/lexer/token.h
    src/frontend/lexer/keyword_table.h
    src/frontend/parser/parser.cpp
    src/frontend/ast/ast.h
    src/frontend/module/module_loader.cpp
    src/middle/typechecker/typechecker.cpp
    src/middle/ownership/ownership.cpp
    src/middle/ownership/heap_ownership.cpp
    src/backend/codegen/codegen.cpp
    src/backend/vm/instruction.h
    src/backend/vm/vm.cpp
    src/backend/vm/natives.h
    src/backend/vm/natives.cpp
    src/backend/native/native_codegen.h
    src/backend/native/native_codegen.cpp
    public/vm_instruction.h
    public/vm_api.h
    public/bridge.h
    public/bridge.cpp
)

# dlsym (FFI của `extern func`) nằm trong libdl trên glibc cũ.
target_link_libraries(True_Dragon_Core PUBLIC ${CMAKE_DL_LIBS})

target_include_directories(True_Dragon_Core PUBLIC
    ${CMAKE_SOURCE_DIR}/Veldanava/compiler/src
    ${CMAKE_SOURCE_DIR}/Veldanava/compiler/src/frontend
    ${CMAKE_SOURCE_DIR}/Veldanava/compiler/src/middle
    ${CMAKE_SOURCE_DIR}/Veldanava/compiler/src/backend
    ${CMAKE_SOURCE_DIR}/Veldanava/compiler/public
    ${CMAKE_SOURCE_DIR}/Veldanava/native/include
)

# When shared, ensure all public functions are exported on Windows so that
# consumers (veldanc, Veldora) can resolve symbols. We also pin the C++ runtime
# library so the EXE and DLL use the same heap / iostream buffers.
if(WIN32 AND BUILD_SHARED_LIBS)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
    target_compile_definitions(True_Dragon_Core PRIVATE True_Dragon_Core_BUILDING=1)
endif()

# Force a single, consistent CRT linkage (MinGW) / C++ runtime (MSVC) between
# the core library and the executables. Without this, cerr / file output from
# the DLL is silently dropped on Windows because the two sides have separate
# FILE* tables.
if(WIN32)
    if(MSVC)
        target_compile_options(True_Dragon_Core PRIVATE /EHsc /MD$<$<CONFIG:Debug>:d>)
    elseif(MINGW)
        target_compile_options(True_Dragon_Core PRIVATE -fno-keep-inline-dllexport)
    endif()
endif()
