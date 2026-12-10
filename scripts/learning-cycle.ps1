param(
    [string]$Incumbent = 'models\hf12',
    [string]$Output = '',
    [ValidateRange(10,100000)][int]$TrainingGames = 100,
    [ValidateRange(2,100000)][int]$EvaluationGames = 100,
    [ValidateRange(1,60000)][int]$BudgetMs = 100,
    [ValidateRange(1,64)][int]$Threads = 4,
    [ValidateRange(1,500)][int]$Epochs = 60,
    [ValidateRange(0,900000000)][int]$Seed = 2026,
    [ValidateRange(10,10000)][int]$MaxPlies = 300,
    [ValidateRange(1,10000000)][int]$Iterations = 100000
)
# Une execution = generation, entrainement hors partie, puis matchs reserves.
# Les fichiers d'evaluation ne sont jamais passes a l'entraineur.
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
Push-Location $repo
try {
    if ($TrainingGames % 2 -or $EvaluationGames % 2) { throw 'Les nombres de matchs doivent etre pairs.' }
    if (!$Output) { $Output = 'runs\cycle-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff') }
    if (Test-Path -LiteralPath $Output) { throw 'Choisir un nouveau dossier de sortie.' }
    $arena = Join-Path $repo 'build\Release\Arena.exe'
    $trainer = Join-Path $repo 'build\Release\TrainValue.exe'
    if (!(Test-Path -LiteralPath $arena) -or !(Test-Path -LiteralPath $trainer)) { throw 'Lancez build.bat.' }
    New-Item -ItemType Directory -Path $Output | Out-Null
    $generation = Join-Path $Output 'generation'
    $candidate = Join-Path $Output 'candidate'
    $evaluation = Join-Path $Output 'evaluation'
    & $arena $Incumbent $Incumbent $generation $TrainingGames $BudgetMs $Threads $Seed $MaxPlies $Iterations 4
    if ($LASTEXITCODE -ne 0) { throw 'Generation interrompue : ne pas entrainer sur une campagne en erreur.' }
    & $trainer --selfplay (Join-Path $generation 'games.qgames') $candidate $Epochs
    if ($LASTEXITCODE -ne 0) { throw 'Entrainement impossible. Verifier notamment le nombre de parties completes distinctes.' }
    # Espaces de graines disjoints pour cette execution (au plus 50 000 paires).
    $evaluationSeed = $Seed + 1000000
    & $arena $candidate $Incumbent $evaluation $EvaluationGames $BudgetMs $Threads $evaluationSeed $MaxPlies $Iterations 4
    if ($LASTEXITCODE -ne 0) { throw 'Evaluation interrompue. Le modele initial est conserve.' }
    Get-Content -LiteralPath (Join-Path $evaluation 'summary.txt')
    Write-Host "Candidat : $candidate"
    Write-Host 'A = candidat, B = ancien modele. Aucune promotion automatique.'
    Write-Host 'Verifier les victoires, interruptions et temps ; confirmer les petits ecarts sur une autre campagne.'
} finally { Pop-Location }
