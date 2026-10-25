@echo off
cd /d "%~dp0"

if not exist "build\Release\sa-cpp.exe" (
    echo Building sa-cpp first...
    call build.bat
    if errorlevel 1 exit /b 1
)

echo Starting GTA San Andreas C++ 3D Viewer...
build\Release\sa-cpp.exe %*
if errorlevel 1 pause
