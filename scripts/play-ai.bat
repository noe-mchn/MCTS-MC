@echo off
setlocal
if /I "%~1"=="--mobility" (
  set "QUORIDOR_PROFILE=Mobility"
  shift /1
)
if /I "%~1"=="--heuristic" (
  set "QUORIDOR_MODEL="
) else (
  if not "%~1"=="" (
    echo Usage: play-ai.bat [--mobility] [--heuristic]
    exit /b 1
  )
  if not defined QUORIDOR_MODEL if exist "%~dp0..\models\full141-v1\value.meta" set "QUORIDOR_MODEL=%~dp0..\models\full141-v1"
  if not defined QUORIDOR_MODEL if exist "%~dp0..\models\hf12\value.meta" set "QUORIDOR_MODEL=%~dp0..\models\hf12"
)
set "AI_BINARY=%~dp0..\build\Release\MonIA.exe"
if not exist "%AI_BINARY%" (
  echo Compilez d'abord : cmake --build build --config Release
  exit /b 1
)
copy /Y "%AI_BINARY%" "%~dp0..\runtime\MonIA.exe" >nul
if errorlevel 1 exit /b 1
pushd "%~dp0..\runtime"
if errorlevel 1 exit /b 1
Quoridor_Player.exe --player1 MonIA --player2 MonIA --threads 4 --budget 1000 --smt 0 --autoKill 1 --log 1 --maxMoves 100
set "GAME_EXIT=%ERRORLEVEL%"
popd
exit /b %GAME_EXIT%
