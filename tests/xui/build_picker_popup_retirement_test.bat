@echo off
setlocal
set "runtime=%~f1"
set "output=%~f2"
cd /d "%~dp0..\.." || exit /b 1
if not defined runtime (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "runtime=%CD%\build"
)
if not exist "%runtime%\xge.dll" exit /b 1
if not exist "%runtime%\xge.lib" exit /b 1
if not defined output set "output=%runtime%"
if not exist "%output%" mkdir "%output%" || exit /b 1
if /i not "%runtime%"=="%output%" copy /y "%runtime%\xge.dll" "%output%\xge.dll" >nul || exit /b 1
set "test=%output%\xui_picker_popup_retirement_test.exe"
gcc -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%test%" tests\xui\xui_picker_popup_retirement_test.c tests\xui\xui_test_proxy.c "%runtime%\xge.lib" -lm
if errorlevel 1 exit /b 1
"%test%"
exit /b %errorlevel%
