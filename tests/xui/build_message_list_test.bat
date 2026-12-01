@echo off
setlocal

set OUT_DIR=build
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

for %%T in (xui_message_list_test xui_message_list_interaction_test xui_message_list_round36_header_button_test) do (
	echo [XUI] Building %%T...
	gcc %FLAGS% %INC% -o "%OUT_DIR%\%%T.exe" "tests\xui\%%T.c" tests\xui\xui_test_proxy.c %LIBS%
	if errorlevel 1 exit /b 1
	"%OUT_DIR%\%%T.exe"
	if errorlevel 1 exit /b 1
	echo [XUI] Tests passed: %OUT_DIR%\%%T.exe
)

endlocal
