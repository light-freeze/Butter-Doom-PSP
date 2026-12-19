@echo off
rem Drop WAD files on this, or run it with the options in README.txt. It builds
rem the music maker from source with Python (see sc55_music.py), then runs it.
setlocal
set PYTHON=python
where py >nul 2>nul && set PYTHON=py -3
%PYTHON% "%~dp0sc55_music.py" %*
if errorlevel 9009 echo Python 3 is needed, from https://www.python.org
echo.
pause
