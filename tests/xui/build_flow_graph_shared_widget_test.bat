@echo off
setlocal
rem Optional arguments: directory containing xge.dll/xge.lib, then output directory.
rem Set XUI_FLOW_GRAPH_SHARED_MEMDEBUG=1 only with an explicit memory-debug SDK directory.
set "SDK_DIR=%~f1"
set "OUT_DIR=%~f2"
pushd "%~dp0\..\.." >nul || exit /b 1

if defined XUI_FLOW_GRAPH_SHARED_MEMDEBUG if not defined SDK_DIR (
	echo XUI_FLOW_GRAPH_SHARED_MEMDEBUG requires a memory-debug SDK directory. >&2
	goto failed
)
if not defined SDK_DIR (
	call tools\build\ensure_xge_dll.bat || goto failed
	set "SDK_DIR=%CD%\build"
)
if not defined OUT_DIR set "OUT_DIR=%CD%\build\flow-graph-shared"
if not exist "%SDK_DIR%\xge.lib" goto missing_sdk
if not exist "%SDK_DIR%\xge.dll" goto missing_sdk
if not exist "%OUT_DIR%" (
	mkdir "%OUT_DIR%" || goto failed
)

set "OUT=%OUT_DIR%\xui_flow_graph_shared_widget_test.exe"
set SRC=tests\xui\xui_flow_graph_shared_widget_test.c tests\xui\xui_test_proxy.c
set FLAGS=-O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXGE_DEBUGMODE=0
if defined XUI_FLOW_GRAPH_SHARED_MEMDEBUG set "FLAGS=%FLAGS% -DXUI_FLOW_GRAPH_SHARED_MEMDEBUG"
set SYSTEM_LIBS=-lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -lwinmm -lavrt
gcc %FLAGS% "-I%SDK_DIR%\source\include" @config/includes.rsp -o "%OUT%" %SRC% "%SDK_DIR%\xge.lib" %SYSTEM_LIBS% || goto failed
for %%F in ("%SDK_DIR%\xge.dll") do set "SDK_DLL=%%~fF"
for %%F in ("%OUT_DIR%\xge.dll") do set "RUN_DLL=%%~fF"
if /i not "%SDK_DLL%"=="%RUN_DLL%" (
	copy /y "%SDK_DLL%" "%RUN_DLL%" >nul || goto failed
)
"%OUT%" || goto failed
popd
exit /b 0

:missing_sdk
echo Missing xge.dll or xge.lib in "%SDK_DIR%". >&2
:failed
popd
exit /b 1
