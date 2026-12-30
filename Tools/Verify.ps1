[CmdletBinding()]
param(
    [ValidateSet('debug','profile','release','all')]
    [string]$Configuration = 'all',
    [switch]$Fresh
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$cmakeCommand = Get-Command cmake.exe -ErrorAction SilentlyContinue
$cmake = if ($cmakeCommand) { $cmakeCommand.Source } else { Join-Path $env:ProgramFiles 'CMake\bin\cmake.exe' }
$ctest = Join-Path (Split-Path $cmake -Parent) 'ctest.exe'
foreach ($tool in @($cmake, $ctest)) {
    if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) { throw "Tool not found: $tool" }
}
function Invoke-EngineBuildStep([string]$Program, [string[]]$Arguments) {
    Write-Host ">> $Program $Arguments"
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Step failed (exit $LASTEXITCODE): $Program $Arguments" }
}
Push-Location -LiteralPath $root
try {
    $configure = @('--preset', 'win64')
    if ($Fresh) { $configure += '--fresh' }
    Invoke-EngineBuildStep $cmake $configure
    $profiles = if ($Configuration -eq 'all') { 'debug','profile','release' } else { $Configuration }
    foreach ($preset in $profiles) {
        Invoke-EngineBuildStep $cmake @('--build','--preset',$preset,'--parallel','8')
        Invoke-EngineBuildStep $ctest @('--preset',$preset,'--output-junit',"results-$preset.xml")
    }
    if ($profiles -contains 'release') {
        Invoke-EngineBuildStep $cmake @('--install','out/build/win64','--config','Release')
    }
} finally {
    Pop-Location
}
