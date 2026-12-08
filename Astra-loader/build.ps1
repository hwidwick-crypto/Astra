param([switch]$Run, [switch]$Test, [ValidateSet('Release','Debug')][string]$Configuration = 'Release')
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
    throw 'Vendored Dear ImGui is missing. Run scripts/prepare_assets.py first.'
}
& $cmakePath -S $projectDir -B (Join-Path $projectDir 'build') -A x64 -DBUILD_TESTING=ON
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
& $cmakePath --build (Join-Path $projectDir 'build') --config $Configuration --parallel
if ($LASTEXITCODE -ne 0) { throw 'Compilation failed.' }
if ($Test) {
    $ctestPath = Join-Path (Split-Path -Parent $cmakePath) 'ctest.exe'
    & $ctestPath --test-dir (Join-Path $projectDir 'build') -C $Configuration --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
}
if ($Run) {
    Start-Process -FilePath (Join-Path $projectDir "bin\$Configuration\RageLoader.exe") -WorkingDirectory (Join-Path $projectDir "bin\$Configuration") -WindowStyle Normal
}
