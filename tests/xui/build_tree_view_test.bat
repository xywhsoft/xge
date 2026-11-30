@echo off
setlocal

set "OUT_DIR=build"
if not "%~1"=="" set "OUT_DIR=%~f1"
set "OUT=%OUT_DIR%\xui_tree_view_test.exe"
set SRC=tests\xui\xui_tree_view_test.c tests\xui\xui_test_proxy.c
set INC=@config/includes.rsp
set FLAGS=-O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXGE_DEBUGMODE=0
set "XGE_LIB=%OUT_DIR%\xge.lib"
set LIBS=-lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -lwinmm -lavrt

where gcc >nul 2>nul
if %errorlevel% neq 0 (
	echo [ERROR] gcc not found in PATH
	exit /b 1
)

if "%~1"=="" (
	call tools\build\ensure_xge_dll.bat || exit /b 1
)
if not exist "%XGE_LIB%" (
	echo [ERROR] Missing %XGE_LIB%
	exit /b 1
)
if not exist "%OUT_DIR%\xge.dll" (
	echo [ERROR] Missing %OUT_DIR%\xge.dll
	exit /b 1
)

echo [XUI] Building xui_tree_view_test...
gcc %FLAGS% %INC% -o "%OUT%" %SRC% "%XGE_LIB%" %LIBS%
if %errorlevel% neq 0 (
	echo [XUI] Build failed
	exit /b 1
)

"%OUT%"
if %errorlevel% neq 0 (
	echo [XUI] Test failed
	exit /b %errorlevel%
)

echo [XUI] Tests passed: %OUT%

set "OUT=%OUT_DIR%\xui_tree_view_reveal_test.exe"
echo [XUI] Building xui_tree_view_reveal_test...
gcc %FLAGS% %INC% -o "%OUT%" tests\xui\xui_tree_view_reveal_test.c "%XGE_LIB%" %LIBS%
if errorlevel 1 exit /b %errorlevel%

"%OUT%"
if errorlevel 1 exit /b %errorlevel%

echo [XUI] Tests passed: %OUT%
endlocal
