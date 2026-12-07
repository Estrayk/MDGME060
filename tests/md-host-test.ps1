param([Parameter(Mandatory=$true)][string]$Compiler)
$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot)
New-Item -ItemType Directory -Force build/host | Out-Null
$env:PATH = (Split-Path $Compiler) + ';' + $env:PATH
$cc = Join-Path (Split-Path $Compiler) 'gcc.exe'
$gme = @('Blip_Buffer','Classic_Emu','Data_Reader','Dual_Resampler','Fir_Resampler',
 'Gme_File','M3u_Playlist','Multi_Buffer','Music_Emu','Sms_Apu','Vgm_Emu','Vgm_Emu_Impl',
 'Ym2413_Emu','Ym2612_Emu','gme')
$zlib = @('adler32','crc32','inflate','inftrees','inffast','zutil',
 'gzclose','gzlib','gzread','gzwrite','deflate','trees')
$flags = @('-O3','-fwrapv','-DNDEBUG','-DGME_TYPE_LIST=gme_vgm_type,gme_vgz_type',
 '-DGME_DISABLE_STEREO_DEPTH=1','-DBLARGG_DISABLE_NOTHROW=',
 '-Ivendor/gme','-Ivendor/zlib','-Isrc')
$objects=@()
foreach ($n in $zlib) {
 $obj="build/host/z_$n.o"
 & $cc @flags -c "vendor/zlib/$n.c" -o $obj
 if($LASTEXITCODE){throw "Failed: $n"}; $objects += $obj
}
$sources = @($gme | ForEach-Object { "vendor/gme/$_.cpp" })
& $Compiler @flags -std=gnu++98 -fno-exceptions -fno-rtti @sources src/engine.cpp tests/engine_test.cpp @objects -o build/host/engine_test.exe
if($LASTEXITCODE){throw 'Test compilation failed'}
& ./build/host/engine_test.exe
if($LASTEXITCODE){throw 'Engine tests failed'}
foreach($kind in @('reference','optimized')) {
 $dir = if($kind -eq 'reference') { 'tests/reference' } else { 'vendor/gme' }
 & $Compiler -O2 -fwrapv -std=gnu++98 "-I$dir" "$dir/Ym2612_Emu.cpp" tests/fm_compare.cpp -o "build/host/fm_$kind.exe"
 if($LASTEXITCODE){throw "FM $kind compilation failed"}
 & "./build/host/fm_$kind.exe" "build/host/fm_$kind.pcm"
 if($LASTEXITCODE){throw "FM $kind execution failed"}
}
$ref=(Get-FileHash build/host/fm_reference.pcm).Hash
$opt=(Get-FileHash build/host/fm_optimized.pcm).Hash
if($ref -ne $opt){throw 'Optimized FM differs from original FM'}
Write-Host 'PASS optimized FM is byte-identical to original: 3072 cases, all 16 SSG settings, all 8 algorithms, LFO/AM/FM transitions, six voices, panning and envelopes.'
& $Compiler -O2 -fwrapv -std=gnu++98 -Ivendor/gme vendor/gme/Ym2612_Emu.cpp vendor/gme/Sms_Apu.cpp vendor/gme/Blip_Buffer.cpp tests/activity_test.cpp -o build/host/activity_test.exe
if($LASTEXITCODE){throw 'Activity test compilation failed'}
& ./build/host/activity_test.exe
if($LASTEXITCODE){throw 'Activity test failed'}
& $Compiler @flags -std=gnu++98 -fno-exceptions -fno-rtti @sources src/engine.cpp tests/stereo_test.cpp @objects -o build/host/stereo_test.exe
if($LASTEXITCODE){throw 'Stereo test compilation failed'}
& ./build/host/stereo_test.exe
if($LASTEXITCODE){throw 'Stereo channel isolation failed'}
& $cc -O2 -Wall -Wextra -DMD_AUDIO_HOST_TEST -Itests -Isrc src/audio.c tests/ahi_transport_test.c -o build/host/ahi_transport_test.exe
if($LASTEXITCODE){throw 'AHI transport test compilation failed'}
& ./build/host/ahi_transport_test.exe
if($LASTEXITCODE){throw 'AHI transport test failed'}
& $cc -O2 -Wall -Wextra -Isrc tests/audio_queue_test.c -o build/host/audio_queue_test.exe
if($LASTEXITCODE){throw 'Direct AHI queue test compilation failed'}
& ./build/host/audio_queue_test.exe
if($LASTEXITCODE){throw 'Direct AHI queue test failed'}
& $Compiler @flags -std=gnu++98 -DFir_Resampler_=Reference_Fir_Resampler_ -DFir_Resampler=Reference_Fir_Resampler -c tests/reference/Fir_Resampler.cpp -o build/host/fir_reference.o
if($LASTEXITCODE){throw 'Reference FIR compilation failed'}
& $Compiler @flags -std=gnu++98 vendor/gme/Fir_Resampler.cpp tests/resampler_compare.cpp build/host/fir_reference.o -o build/host/resampler_compare.exe
if($LASTEXITCODE){throw 'FIR differential test compilation failed'}
& ./build/host/resampler_compare.exe
if($LASTEXITCODE){throw 'FIR differential test failed'}
& $Compiler @flags -std=gnu++98 -fno-exceptions -fno-rtti @sources src/engine.cpp tests/stream_test.cpp @objects -o build/host/stream_test.exe
if($LASTEXITCODE){throw 'Stream test compilation failed'}
& ./build/host/stream_test.exe
if($LASTEXITCODE){throw 'Native stream differential test failed'}
& $Compiler @flags -std=gnu++98 -fno-exceptions -fno-rtti @sources src/engine.cpp tests/file_probe.cpp @objects -o build/host/file_probe.exe
if($LASTEXITCODE){throw 'File probe compilation failed'}
& $Compiler @flags -std=gnu++98 -fno-exceptions -fno-rtti @sources src/engine.cpp tests/header_test.cpp @objects -o build/host/header_test.exe
if($LASTEXITCODE){throw 'Header test compilation failed'}
& ./build/host/header_test.exe
if($LASTEXITCODE){throw 'Header repair test failed'}
