@echo off
cd /d "%~dp0"
echo Configuring sa-cpp with CMake (C++20)...
cmake -B build
if errorlevel 1 (
    echo CMake configure failed.
    pause
    exit /b 1
)
echo Building sa-cpp (Release)...
cmake --build build --config Release
if errorlevel 1 (
    echo Build failed.
    pause
    exit /b 1
)
echo Running unit tests...
build\Release\sa-tests.exe
pause
