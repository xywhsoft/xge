@echo off
setlocal
rem Optional arguments: path to the real xui_document.exe, output directory.
rem Omit the application to build only.
set "APP=%~f1"
set "OUT=%~f2"
cd /d "%~dp0..\.." || exit /b 1
if not defined OUT set "OUT=%CD%\build\document-runtime-uia"
if not exist "%OUT%" mkdir "%OUT%" || exit /b 1
set "TEMP=%OUT%"
set "TMP=%OUT%"
if not defined CC set "CC=gcc"
set "TEST=%OUT%\xui_document_win32_runtime_uia_test.exe"
"%CC%" -std=c11 -O2 -Wall -Wextra -Werror -municode -o "%TEST%" tests\xui\xui_document_win32_runtime_uia_test.c -luser32 -lole32 -loleaut32 -loleacc -luiautomationcore -luuid
if errorlevel 1 exit /b 1
if not defined APP exit /b 0
cd /d "%OUT%" || exit /b 1
"%TEST%" "%APP%"
if errorlevel 1 exit /b 1
"%TEST%" "%APP%" --late
exit /b %errorlevel%
