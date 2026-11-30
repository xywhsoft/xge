@echo off
setlocal DisableDelayedExpansion

rem Argument 1 reuses an existing DLL/import-library pair in an isolated build.
set "OUT_DIR=build"
if not "%~1"=="" set "OUT_DIR=%~f1"
set "OUT=%OUT_DIR%\xui_code_edit_long_line_test.exe"
set SRC=tests\xui\xui_code_edit_long_line_test.c tests\xui\xui_test_proxy.c
set SRC=src\xui\core\xui_unicode.c %SRC%
set INC=@config/includes.rsp
set FLAGS=-O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXGE_DEBUGMODE=0
set "XGE_LIB=%OUT_DIR%\xge.lib"
set LIBS=-lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -lwinmm -lavrt

where gcc >nul 2>nul
if %errorlevel% neq 0 (
	echo [ERROR] gcc not found in PATH
	exit /b 1
)

if not "%~1"=="" goto verify_runtime
if not exist "%OUT_DIR%" (
	mkdir "%OUT_DIR%" || exit /b 1
)
call tools\build\ensure_xge_dll.bat
if %errorlevel% neq 0 exit /b %errorlevel%

:verify_runtime
if not exist "%OUT_DIR%\xge.dll" (
	echo [ERROR] Missing "%OUT_DIR%\xge.dll"; supply an existing XGE build directory.
	exit /b 1
)
if not exist "%XGE_LIB%" (
	echo [ERROR] Missing "%XGE_LIB%"; supply the import library for the selected DLL.
	exit /b 1
)

echo [XUI] Building xui_code_edit_long_line_test...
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

echo [XUI] Tests passed: "%OUT%"
endlocal
