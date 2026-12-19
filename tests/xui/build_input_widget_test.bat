@echo off
setlocal

set OUT_DIR=build
set OUT=%OUT_DIR%\xui_input_widget_test.exe
set SRC=tests\xui\xui_input_widget_test.c
set FLAGS=-O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type
set LIBS= -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -lwinmm -lavrt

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

echo [XUI] Building xui_input_widget_test...
python tests\xui\run_internal.py --sdk "build" --link gcc %FLAGS% -o %OUT% %SRC% %LIBS%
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

set "NATIVE_TEST=%OUT_DIR%\xui_input_widget_win32_decoration_test.exe"
python tests\xui\run_internal.py --sdk "build" --link gcc %FLAGS% -o "%NATIVE_TEST%" tests\xui\xui_input_widget_win32_decoration_test.c %LIBS%
if errorlevel 1 exit /b 1
"%NATIVE_TEST%"
if errorlevel 1 exit /b 1
endlocal
