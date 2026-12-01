@echo off
setlocal
set "runtime=%~f1"
cd /d "%~dp0\..\.." || exit /b 1
if not defined runtime (
    call tools\build\ensure_xge_dll.bat || exit /b 1
    set "runtime=%CD%\build"
)
if not exist "%runtime%\xge.dll" exit /b 1
if not exist "%runtime%\xge.lib" exit /b 1
for %%T in (
    xui_default_font_controls_test
    xui_bar_default_font_test
    xui_tag_step_default_font_test
    xui_dock_timeline_default_font_test
    xui_menu_default_font_test
    xui_menubar_default_font_test
    xui_input_default_font_test
    xui_message_list_default_font_test
    xui_text_edit_default_font_test
    xui_code_edit_default_font_test
    xui_terminal_default_font_test
    xui_window_default_font_test
    xui_find_default_font_test
    xui_text_edit_find_layout_test
    xui_document_find_default_font_test
    xui_file_dialog_default_font_test
    xui_msgbox_default_font_test
    xui_dialog_dependency_font_test
    xui_numeric_input_font_geometry_test
    xui_table_view_default_font_test
    xui_toast_default_font_test
    xui_picker_grid_default_font_test
    xui_property_grid_projection_font_test
    xui_tabs_default_font_test
    xui_progress_default_font_test
) do (
    gcc -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 @config/includes.rsp -o "%runtime%\%%T.exe" tests\xui\%%T.c tests\xui\xui_test_proxy.c "%runtime%\xge.lib" -lm -luser32 -lole32
    if errorlevel 1 exit /b 1
    "%runtime%\%%T.exe"
    if errorlevel 1 exit /b 1
)
exit /b 0
