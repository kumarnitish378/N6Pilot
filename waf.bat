@echo off
rem N6Pilot waf wrapper for Windows: waf configure --board sitl, waf persondetect
python "%~dp0waf" %*
