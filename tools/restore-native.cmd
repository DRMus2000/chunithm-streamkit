@echo off
setlocal
python -B "%~dp0native_mascot.py" restore "%~dp0..\..\SDHD - MATE\data\surfboard" "%~dp0."
if errorlevel 1 echo Restore stopped. Check the message above.
pause
