# Builds ue3pkg.exe (static, llvm-mingw ucrt x86_64). lzxd.c from libmspack (sdk/thirdparty/libmspack, after
# tools/prepare_sdk.py) is compiled in unmodified.
param([Parameter(Mandatory)][string]$LlvmMingw,
      [string]$Mspack = (Join-Path $PSScriptRoot '..\..\..\sdk\thirdparty\libmspack\libmspack\mspack'))
$ErrorActionPreference = 'Stop'
$O = Join-Path $PSScriptRoot 'obj'; New-Item -ItemType Directory -Force $O | Out-Null
& "$LlvmMingw\clang.exe" -O2 -c -I"$Mspack" "$Mspack\lzxd.c" -o "$O\lzxd.o"
if ($LASTEXITCODE) { throw "clang lzxd $LASTEXITCODE" }
& "$LlvmMingw\clang++.exe" -std=c++20 -O2 -static -Wall -Wextra -I"$Mspack" "$PSScriptRoot\main.cpp" "$O\lzxd.o" -o "$PSScriptRoot\ue3pkg.exe"
if ($LASTEXITCODE) { throw "clang++ $LASTEXITCODE" }
