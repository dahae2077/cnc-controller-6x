@echo off
chcp 65001 >nul
cd /d "%~dp0"
pwsh -NoExit -ExecutionPolicy Bypass -File "%~dp0flash.ps1" %*
