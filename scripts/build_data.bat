@echo off
setlocal enabledelayedexpansion
REM Build an Aurora-ready pixelgun360\ folder from your own local PG3D-2.7 (+ optional PG3D-2.8 / extra_weapons) assets.
REM Usage: scripts\build_data.bat C:\path\to\PG3D-2.7 [PG3D-2.8] [extra_weapons] [out_dir]
set "ROOT=%~dp0.."

if "%~1"=="" (
    echo Usage: %~nx0 ^<PG3D-2.7_dir^> [PG3D-2.8_dir] [extra_weapons_dir] [out_dir]
    echo Tip: Run "python tools\packager.py" with no arguments for the GUI app.
    exit /b 1
)

python -c "import PIL" >nul 2>&1
if errorlevel 1 (
    echo Installing required Python dependency ^(Pillow^)...
    python -m pip install -r "%ROOT%\tools\requirements.txt" || exit /b 1
)

set "ARGS=--cli --pg27 "%~1""
if not "%~2"=="" set "ARGS=!ARGS! --pg28 "%~2""
if not "%~3"=="" set "ARGS=!ARGS! --extra-weapons "%~3""
if not "%~4"=="" (
    set "ARGS=!ARGS! --out "%~4""
) else (
    set "ARGS=!ARGS! --out "%ROOT%\dist\pixelgun360""
)

python "%ROOT%\tools\packager.py" !ARGS!
