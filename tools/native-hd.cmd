@echo off
setlocal
choice /c 12 /m "1 = Enable HD, 2 = Restore V3"
if errorlevel 3 exit /b 1
if errorlevel 2 (set "MODE=restore") else (set "MODE=enable")
python -B "%~dp0mascot_hd.py" %MODE%
pause
