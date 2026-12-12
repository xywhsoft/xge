@echo off
setlocal
set "SDK_DIR=%~f2"
cd /d "%~dp0\..\..\.."

if "%~1"=="" exit /b 2
set MODE=%~1
set MAIN=examples\xui\xui_ime_%MODE%\main.c
if not exist "%MAIN%" exit /b 2

set SRC=%MAIN%
set FLAGS=-O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp
set LIBS=-lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt

where gcc >nul 2>nul
if %errorlevel% neq 0 exit /b 1
if not defined SDK_DIR (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "SDK_DIR=%CD%\build"
)
if not exist "%SDK_DIR%\xge.dll" exit /b 2
if not exist "%SDK_DIR%\xge.lib" exit /b 2
set "OUT=%SDK_DIR%\xui_ime_%MODE%.exe"
set "XGE_LIB=%SDK_DIR%\xge.lib"

echo [XUI] Building xui_ime_%MODE%...
gcc %FLAGS% -o "%OUT%" "%SRC%" "%XGE_LIB%" %LIBS%
if %errorlevel% neq 0 exit /b %errorlevel%
echo [XUI] Build successful: %OUT%
endlocal
