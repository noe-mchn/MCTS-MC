@echo off
setlocal
set "TRAIN_BINARY=%~dp0..\build\Release\TrainValue.exe"
if not exist "%TRAIN_BINARY%" (
  echo Lancez build.bat avant l'entrainement.
  exit /b 1
)
set "OUTPUT=%~1"
if not defined OUTPUT set "OUTPUT=%~dp0..\models\generated\hf12"
set "EPOCHS=%~2"
if not defined EPOCHS set "EPOCHS=60"
"%TRAIN_BINARY%" "%~dp0..\data\ml_moves_dataset.csv" "%OUTPUT%" "%EPOCHS%"
exit /b %ERRORLEVEL%
