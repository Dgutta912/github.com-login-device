param([string]$BuildDir, [string]$SourceDir)
$ErrorActionPreference = "Stop"
$Version = "1.0.0"
$bundle = Get-ChildItem -Path $BuildDir -Recurse -Directory -Filter "GUTTA BPM KEY FINDER.vst3" | Select-Object -First 1
if (-not $bundle) { throw "GUTTA BPM KEY FINDER.vst3 not found under $BuildDir" }
$vst3 = $bundle.FullName
$manual = (Resolve-Path (Join-Path $SourceDir "BPM-KEY-FINDER-MANUAL.md")).Path
$dist = Join-Path $BuildDir "dist"
New-Item -ItemType Directory -Force -Path $dist | Out-Null
$distFull = (Resolve-Path $dist).Path
$iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
if (-not (Test-Path $iscc)) {
  choco install innosetup -y --no-progress
}
if (-not (Test-Path $iscc)) { throw "Inno Setup missing - hard fail" }
$iss = @"
[Setup]
AppId={{8C41D2A7-5B6E-4F19-9A03-47534C494346}
AppName=GUTTA BPM KEY FINDER
AppVersion=$Version
AppPublisher=DGUTTA912
DefaultDirName={commonpf64}\Common Files\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputDir=$distFull
OutputBaseFilename=GUTTA-BPM-KEY-FINDER-v$Version-Windows-Setup
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
UninstallDisplayName=GUTTA BPM KEY FINDER $Version

[InstallDelete]
Type: filesandordirs; Name: "{commonpf64}\Common Files\VST3\GUTTA BPM KEY FINDER.vst3"
Type: filesandordirs; Name: "{commonpf64}\Common Files\VST3\GuttaBpmKeyFinder.vst3"
Type: filesandordirs; Name: "{commonpf64}\Common Files\VST3\GUTTA-BPM-KEY-FINDER.vst3"
Type: filesandordirs; Name: "{localappdata}\Programs\Common\VST3\GUTTA BPM KEY FINDER.vst3"
Type: filesandordirs; Name: "{localappdata}\Programs\Common\VST3\GuttaBpmKeyFinder.vst3"
Type: filesandordirs; Name: "{localappdata}\Programs\Common\VST3\GUTTA-BPM-KEY-FINDER.vst3"

[Files]
Source: "$vst3\*"; DestDir: "{commonpf64}\Common Files\VST3\GUTTA BPM KEY FINDER.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "$manual"; DestDir: "{commonappdata}\DGUTTA912\GUTTA BPM KEY FINDER"; Flags: ignoreversion

[Messages]
WelcomeLabel2=This installs GUTTA BPM KEY FINDER $Version (VST3). Any older GUTTA BPM KEY FINDER is removed automatically. After installing, restart your DAW and rescan plugins.
"@
$issPath = Join-Path $BuildDir "bpmkeyfinder-installer.iss"
Set-Content -Path $issPath -Value $iss -Encoding UTF8
& $iscc $issPath
if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed with exit code $LASTEXITCODE" }
$setup = Join-Path $distFull "GUTTA-BPM-KEY-FINDER-v$Version-Windows-Setup.exe"
if (-not (Test-Path $setup)) { throw "Setup.exe not produced" }
Get-FileHash $setup -Algorithm SHA256
