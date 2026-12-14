@echo off
REM ---------------------------------------------------------------------------
REM Wrapper so the publish script runs even when the default PowerShell
REM execution policy is Restricted (the Windows client default).
REM
REM   Scripts\publish-github.cmd
REM   Scripts\publish-github.cmd -SkipCreate
REM   set GITHUB_TOKEN=ghp_...   &&   Scripts\publish-github.cmd
REM ---------------------------------------------------------------------------
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0publish-github.ps1" %*
exit /b %ERRORLEVEL%
