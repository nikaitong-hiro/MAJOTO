[CmdletBinding()]
param(
    [ValidateSet('debug','profile','release','all')]
    [string]$Configuration = 'all',
    [switch]$Fresh,
    [switch]$LocalOnly
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
# Pick up an updated user setting even when launched by an existing IDE.
$majotoTemp = [Environment]::GetEnvironmentVariable('MAJOTO_TEMP','User')
if ($majotoTemp) {
    if (![IO.Path]::IsPathRooted($majotoTemp)) { throw 'Expected an absolute MAJOTO_TEMP path' }
    [void][IO.Directory]::CreateDirectory($majotoTemp)
    $env:TMP = $env:TEMP = $env:TMPDIR = $env:MAJOTO_TEMP = $majotoTemp
}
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
    $publish = $false
    $settings = Join-Path $root 'out/GitHubRelease.json'
    if (!$LocalOnly -and $Configuration -in 'release','all' -and (Test-Path -LiteralPath $settings)) {
        $publish = (Get-Content -LiteralPath $settings -Raw | ConvertFrom-Json).enabled -eq $true
    }
    if ($publish) {
        $python = (Get-Command python.exe).Source
        Invoke-EngineBuildStep $python @('-I','-B','Tools/Publish.py','snapshot')
    }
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
        if ($publish) { Invoke-EngineBuildStep $python @('-I','-B','Tools/Publish.py','publish') }
    }
} finally {
    Pop-Location
}
