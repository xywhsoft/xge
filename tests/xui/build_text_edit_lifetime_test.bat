@echo off
setlocal
python "%~dp0build_text_edit_standalone.py" lifetime %*
exit /b %errorlevel%
