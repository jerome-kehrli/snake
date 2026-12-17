@echo off
rem ===========================================================================
rem  Snake - one click build for Windows 10 / 11 (64 bit)
rem
rem  Double-click this file, or run it from a console:
rem     build_windows.bat            build (Release) and offer to launch
rem     build_windows.bat -Run       build and launch without asking
rem     build_windows.bat -Clean     rebuild from scratch
rem     build_windows.bat -Help      all the options
rem ===========================================================================
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\build_windows.ps1" %*
set RESULT=%ERRORLEVEL%
rem Keep the window open when started from the Explorer.
echo %CMDCMDLINE% | find /i "%~0" >nul && pause
exit /b %RESULT%
