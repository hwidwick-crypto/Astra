param([ValidateSet('Release','Debug')][string]$Configuration = 'Release', [switch]$Run)
$ErrorActionPreference = 'Stop'
$projectDir = $PSScriptRoot
$cmakeCommand = Get-Command cmake -ErrorAction SilentlyContinue
if ($cmakeCommand) {
    $cmakePath = $cmakeCommand.Source
} else {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (!(Test-Path -LiteralPath $vswhere)) { throw 'Install Visual Studio with Desktop development with C++ and CMake.' }
    $vsPath = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $cmakePath = Join-Path $vsPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    if (!(Test-Path -LiteralPath $cmakePath)) { throw 'The C++ CMake tools component is missing.' }
}
if (!(Test-Path -LiteralPath (Join-Path $projectDir 'vendor\imgui\imgui.h'))) {
    throw 'Vendored Dear ImGui is missing.'
}
& $cmakePath -S $projectDir -B (Join-Path $projectDir 'build') -A x64
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
& $cmakePath --build (Join-Path $projectDir 'build') --config $Configuration --parallel
if ($LASTEXITCODE -ne 0) { throw 'Compilation failed.' }
$dll = Join-Path $projectDir "bin\$Configuration\Astra-Main.dll"
if (!(Test-Path -LiteralPath $dll)) { throw "Astra-Main.dll was not produced." }
Write-Host "Built $dll"
if ($Run) {
    Write-Host 'The module is injected by Astra-loader; start it as Administrator and press Inject.'
}