param([Parameter(Mandatory=$true)][string]$Toolchain,[Parameter(Mandatory=$true)][string]$HostCompiler)
$ErrorActionPreference='Stop';Set-Location (Split-Path $PSScriptRoot)
$bin=Join-Path $Toolchain bin;$cc=Join-Path (Split-Path $HostCompiler) gcc.exe
$env:PATH=$bin+';'+(Split-Path $HostCompiler)+';'+$env:PATH
New-Item -ItemType Directory -Force build/asm-test/generated|Out-Null
& "$bin/m68k-amigaos-gcc.exe" -m68060 -mtune=68060 -msoft-float -mcrt=nix20 -c src/ym2612_060.S -o build/asm-test/md-asm.o
if($LASTEXITCODE){throw 'Assembly failed'}
& "$bin/m68k-amigaos-objcopy.exe" -O binary -j .text build/asm-test/md-asm.o build/asm-test/md-asm.bin
if($LASTEXITCODE){throw 'Extraction failed'}
$blob=[IO.File]::ReadAllBytes((Join-Path (Get-Location) 'build/asm-test/md-asm.bin'))
$syms=& "$bin/m68k-amigaos-nm.exe" build/asm-test/md-asm.o
$a=($syms|Select-String ' T _md_fir060_w12$').ToString().Trim() -split '\s+'
$b=($syms|Select-String ' T _md_fir060_w4$').ToString().Trim() -split '\s+'
('static const unsigned md_fir12_offset='+[Convert]::ToInt32($a[0],16)+'; static const unsigned md_fir4_offset='+[Convert]::ToInt32($b[0],16)+'; static const unsigned char md_asm_blob[]={'+($blob -join ',')+'};')|Set-Content build/asm-test/md_asm_blob.h
& $cc -O2 tests/scope/musashi/m68kmake.c -o build/asm-test/m68kmake.exe
if($LASTEXITCODE){throw 'Emulator generator compilation failed'}
& ./build/asm-test/m68kmake.exe build/asm-test/generated tests/scope/musashi/m68k_in.c
if($LASTEXITCODE){throw 'Emulator generation failed'}
& $cc -O2 -Itests/scope/musashi -Ibuild/asm-test/generated -Ibuild/asm-test tests/md_asm_fir_test.c tests/scope/musashi/m68kcpu.c build/asm-test/generated/m68kops.c tests/scope/musashi/softfloat/softfloat.c -lm -o build/asm-test/md-asm-fir.exe
if($LASTEXITCODE){throw 'Emulator compilation failed'}
& ./build/asm-test/md-asm-fir.exe
if($LASTEXITCODE){throw 'Actual FIR ASM test failed'}
