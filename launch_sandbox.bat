@echo off
rem Launch the SANDBOX install (test builds). Never auto-updates, never touches stable.
python "%~dp0mod_workspace\installs.py" launch --target sandbox %*
