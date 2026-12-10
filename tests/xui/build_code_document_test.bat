@echo off
python "%~dp0build_code_document_test.py" %*
exit /b %errorlevel%
