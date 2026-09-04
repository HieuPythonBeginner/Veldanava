@echo off
REM build.cmd - Configure and build Veldanava on Windows.
REM
REM Usage:
REM   build.cmd                       standard build, static core (default)
REM   build.cmd --shared              build core as a shared library
REM   build.cmd --debug               Debug build
REM   build.cmd --clean               nuke build\ before configuring
REM   build.cmd --run <file>          build then run a .veldanava file
REM   build.cmd --generator <name>    force a CMake generator (e.g. Ninja)
REM
REM Requirements: cmake >= 3.16 in PATH, a C++20 compiler.
REM   Recommended on Windows: Visual Studio 2019/2022 (MSVC) or Ninja + MinGW.
REM
REM If the source path contains spaces or non-ASCII characters (e.g. C:\Users\X\OneDrive\...),
REM MinGW Makefiles is known to fail with "No rule to make target". Use --generator Ninja
REM or move the source to a path without spaces.

setlocal EnableDelayedExpansion

set "SCRIPT_DIR=%~dp0"
if "%SCRIPT_DIR:~-1%"=="\" set "SCRIPT_DIR=%SCRIPT_DIR:~0,-1%"
set "BUILD_DIR=%SCRIPT_DIR%\build"
set "BUILD_TYPE=Release"
set "JOBS=%NUMBER_OF_PROCESSORS%"
set "SHARED_FLAG="
set "CLEAN=0"
set "RUN_FILE="
set "GENERATOR="

:parse_args
if "%~1"=="" goto :args_done
if /I "%~1"=="--shared" (
    set "SHARED_FLAG=-DVEL_SHARED_CORE=ON"
    shift
    goto :parse_args
)
if /I "%~1"=="--debug" (
    set "BUILD_TYPE=Debug"
    shift
    goto :parse_args
)
if /I "%~1"=="--clean" (
    set "CLEAN=1"
    shift
    goto :parse_args
)
if /I "%~1"=="--run" (
    set "RUN_FILE=%~2"
    shift
    shift
    goto :parse_args
)
if /I "%~1"=="--generator" (
    set "GENERATOR=%~2"
    shift
    shift
    goto :parse_args
)
if /I "%~1"=="-h" goto :help
if /I "%~1"=="--help" goto :help
echo Unknown option: %~1
exit /b 1

:help
echo Usage: %~nx0 [--shared] [--debug] [--clean] [--run file.veldanava] [--generator NAME]
echo.
echo Generators: "Ninja" (recommended if MinGW Makefiles fails on path with spaces)
exit /b 0

:args_done

REM Auto-pick the best available generator. Order of preference:
REM   1. Ninja (if installed) - fast, handles paths with spaces well
REM   2. MinGW Makefiles (if g++ is in PATH)
REM   3. NMake Makefiles (fallback, requires cl.exe in PATH)
if "%GENERATOR%"=="" (
    where ninja >nul 2>&1
    if not errorlevel 1 (
        set "GENERATOR=Ninja"
        echo [*] Detected Ninja, using it
    ) else (
        where g++ >nul 2>&1
        if not errorlevel 1 (
            set "GENERATOR=MinGW Makefiles"
            echo [*] Detected g++, using MinGW Makefiles
        ) else (
            set "GENERATOR=NMake Makefiles"
            echo [*] Falling back to NMake Makefiles
        )
    )
)

REM Warn if source path has spaces and we're not using Ninja.
echo "%SCRIPT_DIR%" | findstr " " >nul
if not errorlevel 1 (
    if /I not "%GENERATOR%"=="Ninja" (
        echo [!] Source path contains spaces: %SCRIPT_DIR%
        echo [!] Generator %GENERATOR% may fail. Install Ninja for reliability:
        echo [!]     winget install Ninja-build.Ninja
    )
)

if "%CLEAN%"=="1" (
    echo [*] Cleaning %BUILD_DIR%
    if exist "%BUILD_DIR%" rmdir /s /q "%BUILD_DIR%"
)

if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"

set "GENERATOR_ARGS="
if not "%GENERATOR%"=="" set "GENERATOR_ARGS=-G "%GENERATOR%""

echo [*] Configuring (BUILD_TYPE=%BUILD_TYPE%, shared=%SHARED_FLAG%)
cmake -S "%SCRIPT_DIR%" -B "%BUILD_DIR%" -DCMAKE_BUILD_TYPE=%BUILD_TYPE% %SHARED_FLAG% %GENERATOR_ARGS%
if errorlevel 1 exit /b %errorlevel%

echo [*] Building with %JOBS% parallel jobs
cmake --build "%BUILD_DIR%" --parallel %JOBS%
if errorlevel 1 exit /b %errorlevel%

echo [+] Build complete. Artifacts:
if exist "%BUILD_DIR%\veldanc.exe" echo   %BUILD_DIR%\veldanc.exe
if exist "%BUILD_DIR%\velrun.exe"  echo   %BUILD_DIR%\velrun.exe
if exist "%BUILD_DIR%\running_true_dragon_core.exe" echo   %BUILD_DIR%\running_true_dragon_core.exe

if not "%RUN_FILE%"=="" (
    echo [*] Running %RUN_FILE%
    "%BUILD_DIR%\veldanc.exe" "%RUN_FILE%"
)
endlocal
