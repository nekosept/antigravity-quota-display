@echo off
cd /d "%~dp0"
py -3 sender.py --port auto --interval 15 %*
pause
