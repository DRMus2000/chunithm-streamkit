@echo off
python -B "%~dp0live_control.py"
if errorlevel 1 pause
