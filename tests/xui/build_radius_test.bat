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

call :check xui_radius_test
if not errorlevel 1 call :check xui_xge_handles_test "%SystemRoot%\Fonts\segoeui.ttf"
if not errorlevel 1 call :check xui_render_scale_test "%SystemRoot%\Fonts\segoeui.ttf"
set "RESULT=%errorlevel%"
popd
exit /b %RESULT%

:check
gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -include "%SDK%\xge_build_config.h" @config/includes.rsp "tests\xui\%~1.c" "%SDK%\xge.lib" -o "%SDK%\%~1.exe"
if errorlevel 1 exit /b 1
"%SDK%\%~1.exe" %2
exit /b %errorlevel%
