param([string]$Toolchain,[string]$HostCompiler)
$ErrorActionPreference='Stop';Set-Location (Join-Path $PSScriptRoot '../..')
$bin=Join-Path $Toolchain bin;$cc=Join-Path (Split-Path $HostCompiler) gcc.exe;$env:PATH=$bin+';'+(Split-Path $HostCompiler)+';'+$env:PATH
New-Item -ItemType Directory -Force build/scope-test,build/scope-test/generated | Out-Null
& "$bin/m68k-amigaos-gcc.exe" -m68060 -mtune=68060 -msoft-float -mcrt=nix20 -c src/scope_060.S -o build/scope-test/scope.o
if($LASTEXITCODE){throw 'ASM build'}
& "$bin/m68k-amigaos-objcopy.exe" -O binary -j .text build/scope-test/scope.o build/scope-test/scope.bin
if($LASTEXITCODE){throw 'ASM extract'}
$blob=[IO.File]::ReadAllBytes((Join-Path $PWD 'build/scope-test/scope.bin'))
$symbol=& "$bin/m68k-amigaos-nm.exe" build/scope-test/scope.o | Select-String ' T _scope_points_md2x_060$'
if(!$symbol){throw 'Gain symbol missing'}
$offset=[Convert]::ToInt32(($symbol.ToString().Trim() -split '\s+')[0],16)
('static const unsigned scope_gain_offset='+$offset+';static const unsigned char scope_blob[]={'+($blob -join ',')+'};') | Set-Content build/scope-test/blob.h
& $cc -O2 tests/scope/musashi/m68kmake.c -o build/scope-test/m68kmake.exe
if($LASTEXITCODE){throw 'Generator compile'}
& ./build/scope-test/m68kmake.exe build/scope-test/generated tests/scope/musashi/m68k_in.c
if($LASTEXITCODE){throw 'Generator'}
$flags=@('-O2','-Itests/scope/musashi','-Ibuild/scope-test/generated','-Ibuild/scope-test')
& $cc @flags tests/scope/test.c tests/scope/musashi/m68kcpu.c build/scope-test/generated/m68kops.c tests/scope/musashi/softfloat/softfloat.c -lm -o build/scope-test/test.exe
if($LASTEXITCODE){throw 'Emulator test compile'}
& ./build/scope-test/test.exe
if($LASTEXITCODE){throw 'ASM test failed'}

