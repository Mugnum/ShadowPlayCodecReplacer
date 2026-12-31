param([string]$Bridge = "$PSScriptRoot\..\x64\Release\ShadowPlayAudioBridge.dll")

$ErrorActionPreference = 'Stop'
$bridgePath = (Resolve-Path -LiteralPath $Bridge).ProviderPath
$out = New-Item -ItemType Directory -Force -Path "$PSScriptRoot\..\x64\tests"
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vs = & "$([Environment]::GetFolderPath('ProgramFilesX86'))\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'Visual Studio C++ tools required' }
    & "$vs\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
}
Push-Location -LiteralPath $out.FullName
try {
    & cl.exe /nologo /EHsc /W4 /WX /std:c++17 /O2 "$PSScriptRoot\BridgeTests.cpp" mfplat.lib mfuuid.lib ole32.lib
    if ($LASTEXITCODE) { throw 'Test build failed' }
    & .\BridgeTests.exe $bridgePath
    if ($LASTEXITCODE) { throw 'Bridge tests failed' }
} finally {
    Pop-Location
}
