param(
    [string]$Candidate = 'models\full141-v1',
    [string[]]$Opponents = @('heuristic','models\hf12'),
    [string]$Output = '',
    [ValidateRange(2,100000)][int]$GamesPerOpponent = 100,
    [ValidateRange(1,60000)][int]$BudgetMs = 1000,
    [ValidateRange(1,64)][int]$Threads = 4,
    [ValidateRange(0,800000000)][int]$Seed = 84000,
    [ValidateRange(10,10000)][int]$MaxPlies = 300,
    [ValidateRange(1,10000000)][int]$Iterations = 100000
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
Push-Location $repo
try {
    if ($GamesPerOpponent % 2 -or !$Opponents.Count -or $Opponents.Count -gt 100) { throw 'Nombre pair de matchs et 1 a 100 adversaires requis.' }
    if (!$Output) { $Output = 'runs\validation-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff') }
    if (Test-Path -LiteralPath $Output) { throw 'Choisir un nouveau dossier.' }
    $exe = Join-Path $repo 'build\Release\Arena.exe'
    if (!(Test-Path -LiteralPath $exe)) { throw 'Compiler avec build.bat.' }
    foreach ($agent in (@($Candidate) + $Opponents)) {
        if ($agent -ne 'heuristic' -and !(Test-Path -LiteralPath (Join-Path $agent 'value.meta'))) { throw "Modele manquant : $agent" }
    }
    New-Item -ItemType Directory -Path $Output | Out-Null
    $overview = @()
    for ($i=0; $i -lt $Opponents.Count; ++$i) {
        $folder = Join-Path $Output "opponent-$i"
        & $exe $Candidate $Opponents[$i] $folder $GamesPerOpponent $BudgetMs $Threads ($Seed + 100000*$i) $MaxPlies $Iterations 4
        if ($LASTEXITCODE -ne 0) { throw "Erreur pendant l'evaluation contre $($Opponents[$i])." }
        $matches = @(Import-Csv -LiteralPath (Join-Path $folder 'matches.csv'))
        $times = @(Import-Csv -LiteralPath (Join-Path $folder 'timings.csv'))
        foreach ($agent in @('A','B')) {
            # Les nombres C++ sont ecrits avec un point, independamment de la locale FR.
            $values = @($times | Where-Object agent -eq $agent | ForEach-Object { [double]::Parse($_.elapsed_ms,[Globalization.CultureInfo]::InvariantCulture) } | Sort-Object)
            if (!$values.Count) { throw 'Aucune mesure de recherche.' }
            $wins = @($matches | Where-Object winner_agent -eq $agent).Count
            $overview += [PSCustomObject]@{
                Opponent=$Opponents[$i]; Agent=$agent; Games=$matches.Count; Wins=$wins
                Unfinished=@($matches | Where-Object status -ne 'win').Count
                BudgetMs=$BudgetMs; Threads=$Threads
                SearchCount=$values.Count
                OverBudget=@($values | Where-Object { $_ -gt $BudgetMs }).Count
                P95Ms=$values[[int][Math]::Ceiling(0.95*$values.Count)-1]
                P99Ms=$values[[int][Math]::Ceiling(0.99*$values.Count)-1]
                MaxMs=$values[-1]
            }
        }
        $overview | Export-Csv -LiteralPath (Join-Path $Output 'overview.csv') -NoTypeInformation
        Get-Content -LiteralPath (Join-Path $folder 'summary.txt')
    }
    $overview | Format-Table -AutoSize
    Write-Host "A = candidat. B = adversaire indique. Rapport : $Output\overview.csv"
    Write-Host 'Comparaison interne au moteur, sans cout du protocole/arbitre. Aucun modele promu.'
} finally { Pop-Location }
