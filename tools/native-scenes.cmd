@echo off
setlocal
choice /c 12 /m "1 = Enable V2 (gameplay + public scenes), 2 = Restore V1 (gameplay only)"
if errorlevel 3 exit /b 1
if errorlevel 2 (set "MODE=restore") else (set "MODE=enable")
python -B "%~dp0mascot_scenes.py" %MODE% "%~dp0..\..\SDHD - MATE\data\surfboard"
if errorlevel 1 echo Operation stopped. Check the message above.
pause
