@echo off
setlocal
cd /d "%~dp0..\.." || exit /b 1
python tests\xui\run_internal.py xui_table_grid_test %*
exit /b %errorlevel%
