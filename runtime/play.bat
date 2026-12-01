@echo off

set CORES=4
set BUDGET=1000
set SMT=0
set AUTO_KILL=1
set LOG=1
set DEBUG_WALL=0

"Quoridor_Player.exe" ^
    --cores %CORES% ^
    --budget %BUDGET% ^
    --smt %SMT% ^
    --autoKill %AUTO_KILL% ^
	--log %LOG% ^
	--debugWall %DEBUG_WALL%
	REM --player1 MyAI
	REM --player2 MyAI