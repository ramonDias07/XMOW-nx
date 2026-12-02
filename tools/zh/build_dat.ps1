# Builds chinese.dat from the player's own disc (assets/game_root), the Chinese strings and Noto Sans SC.
# Needs ue3pkg.exe (ue3pkg/build.ps1) and Python 3 with fonttools, numpy and Pillow.
param([Parameter(Mandatory)][string]$Strings,     # zh_strings.json
      [Parameter(Mandatory)][string]$FontRegular, # NotoSansSC-Regular.otf
      [Parameter(Mandatory)][string]$FontBold,    # NotoSansSC-Bold.otf
      [string]$GameRoot = (Join-Path $PSScriptRoot '..\..\assets\game_root'),
      [string]$Work = (Join-Path $PSScriptRoot '..\..\out\zh'),
      [string]$Python = 'python')
$ErrorActionPreference = 'Stop'
$U = Join-Path $Work 'upkg'; New-Item -ItemType Directory -Force $U | Out-Null
$C = Join-Path $GameRoot 'WGame\CookedXenon'; $X = Join-Path $PSScriptRoot 'ue3pkg\ue3pkg.exe'
& $X unpack (Join-Path $C 'WGame.xxx') (Join-Path $Work 'WGame.bin'); if ($LASTEXITCODE) { throw "unpack WGame $LASTEXITCODE" }
foreach ($n in 'Engine', 'Startup_int', 'OnlineSubsystemLive_LOC_int', 'sent1a_cin_intro_LOC_int') {
  & $X unpack (Join-Path $C "$n.xxx") (Join-Path $U "$n.bin"); if ($LASTEXITCODE) { throw "unpack $n $LASTEXITCODE" }
}
& $Python -X utf8 (Join-Path $PSScriptRoot 'fontswf\build_dat.py') (Resolve-Path $GameRoot) (Join-Path $Work 'WGame.bin') `
  $Strings (Join-Path $Work 'chinese.dat') $FontRegular $FontBold $U
if ($LASTEXITCODE) { throw "build_dat $LASTEXITCODE" }
