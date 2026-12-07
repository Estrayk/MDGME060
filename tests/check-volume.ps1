param([Parameter(Mandatory=$true)][string]$HostCompiler)
$ErrorActionPreference='Stop';Set-Location (Split-Path $PSScriptRoot)
$cc=Join-Path (Split-Path $HostCompiler) gcc.exe
$env:PATH=(Split-Path $HostCompiler)+';'+$env:PATH
New-Item -ItemType Directory -Force build/volume-test|Out-Null
& $cc -O2 -Wall -Wextra -DMD_AUDIO_HOST_TEST -Itests -Isrc src/audio.c tests/ahi_transport_test.c -o build/volume-test/transport.exe
if($LASTEXITCODE){throw 'AHI transport compile'}
& ./build/volume-test/transport.exe;if($LASTEXITCODE){throw 'AHI transport/volume checks'}
& $cc -O2 -Wall -Wextra -Isrc tests/ahi_direct_volume_test.c -o build/volume-test/direct-volume.exe
if($LASTEXITCODE){throw 'Direct volume compile'}
& ./build/volume-test/direct-volume.exe;if($LASTEXITCODE){throw 'Direct volume checks'}
& $cc -O2 -Wall -Wextra -Isrc tests/paula_direct_test.c -o build/volume-test/planar.exe
if($LASTEXITCODE){throw 'Planar compile'}
& ./build/volume-test/planar.exe;if($LASTEXITCODE){throw 'Planar lifecycle/volume checks'}
