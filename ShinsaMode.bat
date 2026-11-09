@echo off
rem Launch the Develop build in presentation mode (shinsa). See docs/shinsa mode spec.
cd /d "%~dp0"
start "" "x64\Develop\TPSBuildAction.exe" --shinsa
