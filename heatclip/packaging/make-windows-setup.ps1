param([string]$BuildDir, [string]$SourceDir)
$ErrorActionPreference = "Stop"
$Version = "1.0.4"
$bundle = Get-ChildItem -Path $BuildDir -Recurse -Directory -Filter "GUTTA MIXTAPE.vst3" | Select-Object -First 1
if (-not $bundle) { throw "GUTTA MIXTAPE.vst3 not found under $BuildDir" }
$vst3 = $bundle.FullName
$manual = (Resolve-Path (Join-Path $SourceDir "MIXTAPE-MANUAL.md")).Path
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
AppId={{8C41D2A7-5B6E-4F19-9A03-47534C494345}
AppName=GUTTA MIXTAPE
AppVersion=$Version
AppPublisher=DGUTTA912
DefaultDirName={commonpf64}\Common Files\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputDir=$distFull
OutputBaseFilename=GUTTA-MIXTAPE-v$Version-Windows-Setup
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
UninstallDisplayName=GUTTA MIXTAPE $Version

[InstallDelete]
Type: filesandordirs; Name: "{commonpf64}\Common Files\VST3\GUTTA MIXTAPE.vst3"
Type: filesandordirs; Name: "{commonpf64}\Common Files\VST3\GuttaMixtape.vst3"
Type: filesandordirs; Name: "{commonpf64}\Common Files\VST3\GUTTA-MIXTAPE.vst3"
Type: filesandordirs; Name: "{localappdata}\Programs\Common\VST3\GUTTA MIXTAPE.vst3"
Type: filesandordirs; Name: "{localappdata}\Programs\Common\VST3\GuttaMixtape.vst3"
Type: filesandordirs; Name: "{localappdata}\Programs\Common\VST3\GUTTA-MIXTAPE.vst3"

[Files]
Source: "$vst3\*"; DestDir: "{commonpf64}\Common Files\VST3\GUTTA MIXTAPE.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "$manual"; DestDir: "{commonappdata}\DGUTTA912\GUTTA MIXTAPE"; Flags: ignoreversion

[Messages]
WelcomeLabel2=This installs GUTTA MIXTAPE $Version (VST3). Any older GUTTA MIXTAPE is removed automatically. After installing, restart your DAW and rescan plugins.
"@
$issPath = Join-Path $BuildDir "mixtape-installer.iss"
Set-Content -Path $issPath -Value $iss -Encoding UTF8
& $iscc $issPath
if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed with exit code $LASTEXITCODE" }
$setup = Join-Path $distFull "GUTTA-MIXTAPE-v$Version-Windows-Setup.exe"
if (-not (Test-Path $setup)) { throw "Setup.exe not produced" }
# Portable SHA256: Get-FileHash missing on some runners (broke v1.0.4 Windows run 50441266639).
# .NET works in Windows PowerShell 5.1 and pwsh; certutil fallback; hash is log-only, never fatal.
try {
  $sha = [System.Security.Cryptography.SHA256]::Create()
  $stream = [System.IO.File]::OpenRead($setup)
  try { $hashBytes = $sha.ComputeHash($stream) } finally { $stream.Dispose(); $sha.Dispose() }
  $hash = -join ($hashBytes | ForEach-Object { $_.ToString("x2") })
  Write-Host "SHA256 $hash  $setup"
} catch {
  Write-Host "SHA256 via certutil fallback: $_"
  & certutil -hashfile $setup SHA256
}
# Artifact transport: existing workflow uploads only the VST3
# bundle, so ride Setup.exe inside its Resources. The Setup
# payload was built BEFORE this copy, so the installed
# plugin never contains Setup.exe.
$res = Join-Path $vst3 "Contents\Resources"
New-Item -ItemType Directory -Force -Path $res | Out-Null
Copy-Item $setup -Destination (Join-Path $res "GUTTA-MIXTAPE-Setup.exe") -Force
