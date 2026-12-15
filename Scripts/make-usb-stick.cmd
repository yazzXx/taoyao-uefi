@echo off
rem ---------------------------------------------------------------------------
rem  Wrapper for systems where running .ps1 directly is blocked by execution
rem  policy. Same arguments as make-usb-stick.ps1.
rem
rem    Scripts\make-usb-stick.cmd -Target E:\
rem    Scripts\make-usb-stick.cmd -Target E:\ -Format
rem ---------------------------------------------------------------------------
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0make-usb-stick.ps1" %*
endlocal
