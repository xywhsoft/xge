@echo off
setlocal

set "OUT_DIR=build"
if not "%~1"=="" set "OUT_DIR=%~1"
if "%~1"=="" (
	call tools\build\ensure_xge_dll.bat || exit /b 1
)

if not exist "%OUT_DIR%\xge.lib" exit /b 1
if not exist "%OUT_DIR%\xge.dll" exit /b 1
gcc -O2 -Wall -Wextra -DXGE_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%OUT_DIR%\xui_workflow_same_model_test.exe" tests\xui\xui_workflow_same_model_test.c tests\xui\xui_test_proxy.c "%OUT_DIR%\xge.lib" -lm || exit /b 1
"%OUT_DIR%\xui_workflow_same_model_test.exe"
exit /b %errorlevel%
