$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true') {
    throw 'Requires a disposable GitHub runner'
}

$folder = "$env:LOCALAPPDATA\Programs\Common\VST3"
$bundle = "$folder\BP Align.vst3"
if (Test-Path $bundle) { throw 'BP Align is already installed' }
$setup = Start-Process 'dist\BP-Align-Windows-x64.exe' -Wait -PassThru -ArgumentList '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART'
if ($setup.ExitCode) { throw "Installer exited with code $($setup.ExitCode)" }

$info = Get-Content -Raw "$bundle\Contents\Resources\moduleinfo.json" | ConvertFrom-Json
if ($info.Version -ne $env:VERSION) { throw 'Installed version differs from release' }
if ($info.Classes.Category -notcontains 'ARA Main Factory Class') { throw 'Missing ARA factory' }
function Compare-InstalledFile($source, $installed) {
    if ((Get-FileHash $source).Hash -ne (Get-FileHash $installed).Hash) {
        throw "Installed file differs from source at $installed"
    }
}
$binary = 'BP Align.vst3\Contents\x86_64-win\BP Align.vst3'
Compare-InstalledFile "build\BPAlign_artefacts\Release\VST3\$binary" "$folder\$binary"
Compare-InstalledFile 'README.md' "$folder\BP Align README.md"
Compare-InstalledFile 'third_party\nvda_controller\LICENSE' "$bundle\Contents\Resources\NVDA-LICENSE.txt"
& build/bin/Release/validator.exe $bundle
if ($LASTEXITCODE) { throw 'VST3 validation failed' }
