@echo off
setlocal

set "OUT_DIR=build"
if not "%~1"=="" set "OUT_DIR=%~1"
set INC=@config/includes.rsp
set FLAGS=-O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXGE_DEBUGMODE=0
set "XGE_LIB=%OUT_DIR%\xge.lib"
set LIBS="%XGE_LIB%" -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -lwinmm -lavrt

where gcc >nul 2>nul
if %errorlevel% neq 0 (
	echo [ERROR] gcc not found in PATH
	exit /b 1
)

if "%~1"=="" (
	call tools\build\ensure_xge_dll.bat || exit /b 1
)

if not exist "%XGE_LIB%" exit /b 1
if not exist "%OUT_DIR%\xge.dll" exit /b 1

for %%T in (xui_workflow_interaction_test xui_workflow_context_reentry_test) do (
	echo [XUI] Building %%T...
	gcc %FLAGS% %INC% -o "%OUT_DIR%\%%T.exe" "tests\xui\%%T.c" tests\xui\xui_test_proxy.c %LIBS% || exit /b 1
	"%OUT_DIR%\%%T.exe" || exit /b 1
	echo [XUI] Tests passed: %OUT_DIR%\%%T.exe
)

endlocal
