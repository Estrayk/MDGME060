param([Parameter(Mandatory=$true)][string]$Compiler)
$ErrorActionPreference='Stop';Set-Location (Split-Path $PSScriptRoot)
if(!(Test-Path build/host/objects.txt)){throw 'Run tests/build-host.ps1 first'}
$cc=Join-Path (Split-Path $Compiler) gcc.exe
$f=@('-O3','-fwrapv','-fno-strict-aliasing','-DNDEBUG','-DZ_HAVE_UNISTD_H','-Isrc','-Ivendor/zlib','-DNEO_VERIFY','-DNEO_NARROW','-DNEO_COMPACT','-DNEO_DATA_ALIGN','-DNEO_PCM_TABLES','-DNEO_PCM_ALIGN','-DNEO_MIX_FAST','-DNEO_DIV_SHIFT','-falign-functions=16','-falign-loops=16')
& $cc @f -c src/neo_core.c -o build/host/neo_n1_verified.o
if($LASTEXITCODE){throw 'Verification core'}
$objects=@(Get-Content build/host/objects.txt | Where-Object {$_ -notmatch '/neo_core.o$'})
& $Compiler @f -std=gnu++11 tests/neo_n1_core_test.cpp @objects build/host/neo_n1_verified.o -lm -o build/host/neo_n1_core_test.exe
if($LASTEXITCODE){throw 'Verification link'}
& ./build/host/neo_n1_core_test.exe
if($LASTEXITCODE){throw 'N1 core test'}
& ./build/host/neo_facade_test.exe tests/neo-n1-gain.vgm
if($LASTEXITCODE){throw 'Generic-gain GUI facade'}
