@echo off
setlocal
python "%~dp0build_drag_drop_reentry_test.py" %*
exit /b %errorlevel%
