@echo off
setlocal

set OUT_DIR=build
set OUT=%OUT_DIR%\xui_timeline_view_test.exe
set SRC=tests\xui\xui_timeline_view_test.c tests\xui\xui_test_proxy.c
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

echo [XUI] Building xui_timeline_view_test...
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

%OUT% --audit
if %errorlevel% neq 0 (
	echo [XUI] Timeline audit failed
	exit /b %errorlevel%
)

%OUT% --accessibility-events
if errorlevel 1 exit /b 1
%OUT% --span-hit-audit
if errorlevel 1 exit /b 1
%OUT% --span-hit-win32-audit
if errorlevel 1 exit /b 1

echo [XUI] Tests passed: %OUT%
endlocal
