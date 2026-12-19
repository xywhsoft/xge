@echo off
setlocal

set OUT_DIR=build
set OUT=%OUT_DIR%\xui_code_edit_test.exe
set SRC=tests\xui\xui_code_edit_test.c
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

echo [XUI] Building xui_code_edit_test...
python tests\xui\run_internal.py --sdk "build" --link gcc %FLAGS% -o %OUT% %SRC% %LIBS%
if %errorlevel% neq 0 (
	echo [XUI] Build failed
	exit /b 1
)

%OUT%
if %errorlevel% neq 0 (
	echo [XUI] Tests failed
	exit /b 1
)

echo [XUI] Tests passed: %OUT%

%OUT% --interrupted-ime || exit /b 1

set GUTTER=%OUT_DIR%\xui_code_edit_gutter_test.exe
python tests\xui\run_internal.py --sdk "build" --link gcc %FLAGS% -o %GUTTER% tests\xui\xui_code_edit_gutter_test.c %LIBS% || exit /b 1
%GUTTER% || exit /b 1

set COPY_SCROLL=%OUT_DIR%\xui_code_edit_copy_scroll_test.exe
python tests\xui\run_internal.py --sdk "build" --link gcc %FLAGS% -o %COPY_SCROLL% tests\xui\xui_code_edit_copy_scroll_test.c %LIBS% || exit /b 1
%COPY_SCROLL% || exit /b 1

set SELECTION_REENTRY=%OUT_DIR%\xui_code_edit_selection_reentry_test.exe
python tests\xui\run_internal.py --sdk "build" --link gcc %FLAGS% -o %SELECTION_REENTRY% tests\xui\xui_code_edit_selection_reentry_test.c %LIBS% || exit /b 1
%SELECTION_REENTRY% || exit /b 1

set ACCESSIBLE_TEXT=%OUT_DIR%\xui_code_edit_accessible_text_test.exe
python tests\xui\run_internal.py --sdk "build" --link gcc %FLAGS% -o %ACCESSIBLE_TEXT% tests\xui\xui_code_edit_accessible_text_test.c %LIBS% || exit /b 1
%ACCESSIBLE_TEXT% || exit /b 1
%ACCESSIBLE_TEXT% --line-units || exit /b 1
%ACCESSIBLE_TEXT% --cold-line || exit /b 1
%ACCESSIBLE_TEXT% --bounded || exit /b 1
set VIEWPORT=%OUT_DIR%\xui_code_edit_viewport_test.exe
python tests\xui\run_internal.py --sdk "build" --link gcc %FLAGS% -o %VIEWPORT% tests\xui\xui_code_edit_viewport_test.c %LIBS% || exit /b 1
%VIEWPORT% || exit /b 1

set INLAY=%OUT_DIR%\xui_code_edit_inlay_test.exe
python tests\xui\run_internal.py --sdk "build" --link gcc %FLAGS% -o %INLAY% tests\xui\xui_code_edit_inlay_test.c %LIBS% || exit /b 1
%INLAY% || exit /b 1
endlocal
