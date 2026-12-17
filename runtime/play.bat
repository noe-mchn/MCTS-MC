@echo off

set THREADS=4
set BUDGET=1000
set MAX_MOVES=100
set GAMES=1
set SMT=0
set USE_ALL_CORES=0
set AUTO_KILL=1
set LOG=1
set DEBUG_WALL=0

"Quoridor_Player.exe" ^
    --threads %THREADS% ^
    --budget %BUDGET% ^
	--maxMoves %MAX_MOVES% ^
	--games %GAMES% ^
    --smt %SMT% ^
	--useAllCores %USE_ALL_CORES% ^
    --autoKill %AUTO_KILL% ^
	--log %LOG% ^
	--debugWall %DEBUG_WALL%
	--player1 regis
	--player2 ludwig