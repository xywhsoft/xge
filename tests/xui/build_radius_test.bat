@echo off
setlocal
pushd "%~dp0..\.." >nul || exit /b 1
set "SDK=%~1"
if not defined SDK (
	set "SDK=build"
	call tools\build\ensure_xge_dll.bat
	if errorlevel 1 (
		popd
		exit /b 1
	)
)

gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -include "%SDK%\xge_build_config.h" @config/includes.rsp tests\xui\xui_radius_test.c "%SDK%\xge.lib" -o "%SDK%\xui_radius_test.exe"
if not errorlevel 1 "%SDK%\xui_radius_test.exe"
set "RESULT=%errorlevel%"
popd
exit /b %RESULT%
