param(
    [string]$AgentA = 'models\hf12',
    [string]$AgentB = 'heuristic',
    [string]$Output = '',
    [ValidateRange(2,100000)][int]$Games = 100,
    [ValidateRange(1,60000)][int]$BudgetMs = 100,
    [ValidateRange(1,64)][int]$Threads = 4,
    [ValidateRange(0,1000000000)][int]$Seed = 2026,
    [ValidateRange(10,10000)][int]$MaxPlies = 300,
    [ValidateRange(1,10000000)][int]$Iterations = 100000,
    [ValidateRange(0,8)][int]$OpeningPlies = 4,
    [switch]$ReferenceB,
    [switch]$ClassicWallsB
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
Push-Location $repo
try {
    if (!$Output) { $Output = 'runs\arena-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff') }
    $exe = Join-Path $repo 'build\Release\Arena.exe'
    if (!(Test-Path -LiteralPath $exe)) { throw 'Compilez avec build.bat avant de lancer les matchs.' }
    if ($ReferenceB -and $ClassicWallsB) { throw 'Choisir un seul mode de comparaison pour B.' }
    & $exe $AgentA $AgentB $Output $Games $BudgetMs $Threads $Seed $MaxPlies $Iterations $OpeningPlies ([int]$ReferenceB.IsPresent) ([int]$ClassicWallsB.IsPresent)
    if ($LASTEXITCODE -ne 0) { throw "Arena a echoue (code $LASTEXITCODE). Consultez les journaux." }
    Get-Content -LiteralPath (Join-Path $Output 'summary.txt')
    Write-Host "Resultats : $Output"
} finally { Pop-Location }
