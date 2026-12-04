@echo off
setlocal

set OUT_DIR=build
set OUT=%OUT_DIR%\xui_menu_test.exe
set SRC=tests\xui\xui_menu_test.c tests\xui\xui_test_proxy.c
set INC=@config/includes.rsp
set FLAGS=-O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXGE_DEBUGMODE=0
set XGE_LIB=%OUT_DIR%\xge.lib
set LIBS=%XGE_LIB% -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -lwinmm -lavrt

where gcc >nul 2>nul
if %errorlevel% neq 0 (
	echo [ERROR] gcc not found in PATH
	exit /b 1
)

if not exist %OUT_DIR% (
	mkdir %OUT_DIR% || exit /b 1
)

call tools\build\ensure_xge_dll.bat
if %errorlevel% neq 0 exit /b %errorlevel%

echo [XUI] Building xui_menu_test...
gcc %FLAGS% %INC% -o %OUT% %SRC% %LIBS%
if %errorlevel% neq 0 (
	echo [XUI] Build failed
	exit /b 1
)

%OUT%
if %errorlevel% neq 0 (
	echo [XUI] Test failed
	exit /b %errorlevel%
)

echo [XUI] Tests passed: %OUT%
set PLACEMENT=%OUT_DIR%\xui_menu_submenu_placement_test.exe
gcc %FLAGS% %INC% -o %PLACEMENT% tests\xui\xui_menu_submenu_placement_test.c tests\xui\xui_test_proxy.c %LIBS% || exit /b 1
%PLACEMENT% || exit /b 1
%PLACEMENT% --copy-failure || exit /b 1
endlocal
