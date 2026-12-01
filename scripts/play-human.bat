@echo off
setlocal
pushd "%~dp0..\runtime"
if errorlevel 1 exit /b 1
Quoridor_Player.exe --cores 4 --budget 1000 --smt 0 --autoKill 1 --log 1 --debugWall 0
set "GAME_EXIT=%ERRORLEVEL%"
popd
exit /b %GAME_EXIT%
