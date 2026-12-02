@echo off
setlocal
python "%~dp0build_text_edit_standalone.py" display %*
exit /b %errorlevel%
