@echo off
setlocal
pushd "%~dp0..\.." || exit /b 1

call tools\build\ensure_xge_dll.bat
if errorlevel 1 (popd & exit /b 1)
gcc -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -DXGE_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp ^
    -o build\xui_document_audit_test.exe tests\xui\xui_document_audit_test.c tests\xui\xui_test_proxy.c ^
    build\xge.lib -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lole32 -lwinmm -lavrt
if errorlevel 1 (popd & exit /b 1)
for %%c in (document-default-noop document-markdown-defaults view-source-affinity view-live-affinity view-rebind-drop view-link-cursor view-link-whitespace view-link-padding view-link-wrapped-scroll editor-rebind-format) do (
    build\xui_document_audit_test.exe %%c
    if errorlevel 1 (popd & exit /b 1)
)
popd
exit /b 0
