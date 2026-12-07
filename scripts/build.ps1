# Construction locale Windows x64. Aucun chemin propre a un utilisateur.
# Peut etre lance directement ou avec build.bat a la racine du depot.
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Invoke-Checked {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Echec de $([System.IO.Path]::GetFileName($Program)) (code $LASTEXITCODE)."
    }
}

try {
    $projectRoot = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
    if (-not (Test-Path -LiteralPath (Join-Path $projectRoot 'CMakeLists.txt'))) {
        throw 'CMakeLists.txt introuvable. Gardez build.bat et scripts/build.ps1 dans le depot.'
    }

    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) {
        throw 'Installez Visual Studio 2022 ou 2026 (ou Build Tools) avec Developpement Desktop en C++, CMake et un SDK Windows.'
    }
    $installations = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json
    if ($LASTEXITCODE -ne 0) { throw 'La detection de Visual Studio a echoue.' }
    $instances = @($installations | ConvertFrom-Json)
    if ($instances.Count -eq 0) {
        throw 'Outils C++ absents : ajoutez Developpement Desktop en C++ dans Visual Studio Installer, avec un SDK Windows.'
    }
    $vs = $instances[0]
    $major = ([version]$vs.installationVersion).Major
    switch ($major) {
        17 { $generator = 'Visual Studio 17 2022' }
        18 { $generator = 'Visual Studio 18 2026' }
        default { throw "Version Visual Studio non prise en charge : $major. Utilisez Visual Studio 2022 ou 2026." }
    }

    $candidates = @(
        (Join-Path $vs.installationPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe')
    )
    $pathCMake = Get-Command cmake.exe -ErrorAction SilentlyContinue
    if ($pathCMake) { $candidates += $pathCMake.Source }
    $cmake = $null
    foreach ($candidate in $candidates) {
        if (-not (Test-Path -LiteralPath $candidate)) { continue }
        $versionText = (& $candidate --version | Out-String)
        if ($LASTEXITCODE -ne 0) { continue }
        if ($versionText -notmatch 'cmake version (\d+\.\d+\.\d+)') { continue }
        if ([version]$Matches[1] -lt [version]'3.24.0') { continue }
        $helpText = (& $candidate --help | Out-String)
        if ($LASTEXITCODE -ne 0 -or -not $helpText.Contains($generator)) { continue }
        $testCandidate = Join-Path (Split-Path -Parent $candidate) 'ctest.exe'
        if (-not (Test-Path -LiteralPath $testCandidate)) { continue }
        $cmake = $candidate
        break
    }
    if (-not $cmake) {
        throw 'CMake compatible introuvable. Mettez a jour les outils CMake dans Visual Studio Installer (CMake 3.24 minimum ; generateur de votre Visual Studio requis).'
    }
    $ctest = Join-Path (Split-Path -Parent $cmake) 'ctest.exe'
    $buildDir = Join-Path $projectRoot 'build'

    Write-Host "Visual Studio : $($vs.installationPath)"
    Write-Host "CMake : $cmake"
    Write-Host "`n[1/3] Configuration Release x64"
    # --fresh regenere le cache : un cache copie depuis un autre PC ne doit
    # jamais imposer ses anciens chemins. Les sources ne sont pas modifiees.
    Invoke-Checked -Program $cmake -Arguments @('--fresh', '-S', $projectRoot, '-B', $buildDir,
        '-G', $generator, '-A', 'x64', "-DCMAKE_GENERATOR_INSTANCE=$($vs.installationPath)", '-DBUILD_TESTING=ON')
    Write-Host "`n[2/3] Compilation"
    Invoke-Checked -Program $cmake -Arguments @('--build', $buildDir, '--config', 'Release')
    Write-Host "`n[3/3] Tests"
    Invoke-Checked -Program $ctest -Arguments @('--test-dir', $buildDir, '-C', 'Release', '--output-on-failure')

    $executable = Join-Path $buildDir 'Release\MonIA.exe'
    if (-not (Test-Path -LiteralPath $executable)) { throw "Executable attendu introuvable : $executable" }
    Write-Host "`nCompilation et tests reussis." -ForegroundColor Green
    Write-Host "IA : $executable"
    Write-Host 'Pour jouer, lancez scripts\play-ai.bat.'
    exit 0
} catch {
    Write-Host "`nERREUR : $($_.Exception.Message)" -ForegroundColor Red
    Write-Host 'Aucune installation automatique. Verifiez les composants C++, CMake et SDK Windows dans Visual Studio Installer.'
    exit 1
}
