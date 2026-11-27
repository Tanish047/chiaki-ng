@echo off
rem Runs the tester's two automatic checks and shows the result.
cd /d "%~dp0"
chiaki-kbm-tester.exe --kbm-check > kbm-check-result.txt 2>&1
type kbm-check-result.txt
echo.
echo The result is also in kbm-check-result.txt in this folder.
pause
