param(
    [string]$Incumbent = 'models\full141-v1',
    [string[]]$Opponents = @('heuristic'),
    [string[]]$ReplayFiles = @(),
    [string]$Output = '',
    [ValidateRange(10,100000)][int]$TrainingGames = 100,
    [ValidateRange(2,100000)][int]$EvaluationGames = 100,
    [ValidateRange(1,60000)][int]$BudgetMs = 1000,
    [ValidateRange(1,64)][int]$Threads = 4,
    [ValidateRange(1,500)][int]$Epochs = 60,
    [ValidateRange(0.000001,1.0)][double]$LearningRate = 0.01,
    [ValidateRange(0,700000000)][int]$Seed = 2026,
    [ValidateRange(10,10000)][int]$MaxPlies = 300,
    [ValidateRange(1,10000000)][int]$Iterations = 100000,
    [switch]$Fresh,
    [switch]$WeightsOnly
)
# Resume par defaut les poids FULL141 et leur historique. Les anciennes donnees
# ne sont jamais cherchees recursivement dans runs : seules les sources explicites
# et le replay du parent sont autorises, pour ne pas absorber les evaluations.
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
Push-Location $repo
try {
    if ($TrainingGames % 2 -or $EvaluationGames % 2) { throw 'Les nombres de matchs doivent etre pairs.' }
    if ($Fresh -and $WeightsOnly) { throw '-Fresh et -WeightsOnly sont incompatibles.' }
    if (!$Output) { $Output = 'runs\cycle-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff') }
    if (Test-Path -LiteralPath $Output) { throw 'Choisir un nouveau dossier de sortie.' }
    $arena = Join-Path $repo 'build\Release\Arena.exe'
    $trainer = Join-Path $repo 'build\Release\TrainValue.exe'
    if (!(Test-Path -LiteralPath $arena) -or !(Test-Path -LiteralPath $trainer)) { throw 'Lancez build.bat.' }
    $agents = @($Incumbent) + @($Opponents | Where-Object { $_ -ne $Incumbent } | Select-Object -Unique)
    if ($agents.Count -gt 100 -or $TrainingGames -lt 2*$agents.Count) { throw 'Prevoir au moins deux parties par adversaire, maximum 100 adversaires.' }
    foreach ($agent in $agents) {
        if ($agent -ne 'heuristic' -and !(Test-Path -LiteralPath (Join-Path $agent 'network.nn'))) { throw "Modele manquant : $agent" }
    }
    foreach ($file in $ReplayFiles) { if (!(Test-Path -LiteralPath $file)) { throw "Journal manquant : $file" } }
    if (!$Fresh) {
        if ($Incumbent -eq 'heuristic') { throw 'Utiliser -Fresh pour demarrer depuis une heuristique.' }
        if ((Get-Content -LiteralPath (Join-Path $Incumbent 'value.meta') -Raw).Trim() -ne 'QUORIDOR_VALUE_FULL141_ABSOLUTE_V1') { throw 'Reprise reservee a FULL141 ; utiliser -Fresh pour un modele HF12.' }
        if (!$WeightsOnly) {
            if (Test-Path -LiteralPath (Join-Path $Incumbent 'partitions.txt')) {
                if (!(Test-Path -LiteralPath (Join-Path $Incumbent 'replay.qgames'))) { throw 'Historique replay.qgames manquant.' }
            } else {
                $report = Join-Path $Incumbent 'training.txt'
                $split = Join-Path $Incumbent 'split.csv'
                if (!(Test-Path -LiteralPath $report) -or !(Test-Path -LiteralPath $split)) { throw 'Historique absent. Fournir training.txt/split.csv et le journal source, ou accepter explicitement -WeightsOnly.' }
                $sourceLine = @(Get-Content -LiteralPath $report | Where-Object { $_.StartsWith('Source=') })
                if (!$sourceLine.Count -or !(Test-Path -LiteralPath $sourceLine[-1].Substring(7))) { throw 'Journal source de l ancien modele introuvable. Utiliser -WeightsOnly uniquement si cet historique est perdu.' }
            }
        }
    }
    New-Item -ItemType Directory -Path $Output | Out-Null
    $journals = @()
    # TrainingGames est le TOTAL, reparti par paires entre autojeu et adversaires.
    $pairs = [int]($TrainingGames/2)
    for ($i=0; $i -lt $agents.Count; ++$i) {
        $count = 2*([int][Math]::Floor($pairs/$agents.Count) + [int]($i -lt ($pairs % $agents.Count)))
        $generation = Join-Path $Output "generation-$i"
        & $arena $Incumbent $agents[$i] $generation $count $BudgetMs $Threads ($Seed+100000*$i) $MaxPlies $Iterations 4
        if ($LASTEXITCODE -ne 0) { throw 'Generation en erreur ; aucun entrainement lance.' }
        $journals += Join-Path $generation 'games.qgames'
    }
    $candidate = Join-Path $Output 'candidate'
    $arguments = @('--selfplay',$journals[0],$candidate,"$Epochs",'--seed',"$Seed",'--learning-rate',$LearningRate.ToString([Globalization.CultureInfo]::InvariantCulture))
    if (!$Fresh) { $arguments += @('--resume',$Incumbent) }
    if ($WeightsOnly) { $arguments += '--weights-only' }
    foreach ($file in (@($journals | Select-Object -Skip 1) + $ReplayFiles)) { $arguments += @('--replay',$file) }
    & $trainer @arguments
    if ($LASTEXITCODE -ne 0) { throw 'Entrainement interrompu. Ancien modele conserve.' }
    $evaluation = Join-Path $Output 'evaluation'
    # Les graines reservees sont hors des plages de cette generation.
    & (Join-Path $PSScriptRoot 'validate-ai.ps1') -Candidate $candidate -Opponents $agents -Output $evaluation -GamesPerOpponent $EvaluationGames -BudgetMs $BudgetMs -Threads $Threads -Seed ($Seed+20000000) -MaxPlies $MaxPlies -Iterations $Iterations
    Write-Host "Candidat : $candidate"
    Write-Host 'Aucune promotion automatique. Conserver replay.qgames et partitions.txt pour la prochaine reprise.'
} finally { Pop-Location }
