param([string]$Compiler)
$ErrorActionPreference='Stop'
& "$PSScriptRoot/md-host-test.ps1" -Compiler $Compiler
if($LASTEXITCODE){throw 'MD regression failed'}
Set-Location (Split-Path $PSScriptRoot)
$cc=Join-Path (Split-Path $Compiler) gcc.exe
$flags=@('-O3','-fwrapv','-DNDEBUG','-DZ_HAVE_UNISTD_H','-DGME_TYPE_LIST=gme_vgm_type,gme_vgz_type','-DGME_DISABLE_STEREO_DEPTH=1','-DBLARGG_DISABLE_NOTHROW=','-Ivendor/gme','-Ivendor/zlib','-Isrc','-Ivendor/adplug','-Ivendor/libbinio')
$objects=@(Get-ChildItem build/host/z_*.o | ForEach-Object {$_.FullName})
foreach($file in @('vendor/adplug/d00.cpp','vendor/adplug/player.cpp','vendor/adplug/fprovide.cpp','vendor/adplug/rad2.cpp','vendor/adplug/hsc.cpp','vendor/libbinio/binio.cpp','vendor/libbinio/binfile.cpp','src/adplug_glue.cpp','src/opl_engine.cpp','src/vgm_opl.cpp')){
 $obj='build/host/opl_'+([IO.Path]::GetFileNameWithoutExtension($file))+'.o'
 & $Compiler @flags -std=gnu++11 -fno-exceptions -fno-rtti -c $file -o $obj
 if($LASTEXITCODE){throw "Compile: $file"};$objects+=$obj
}
foreach($n in @('debug','fmopl')){
 $obj="build/host/opl_$n.o";& $cc @flags -c "vendor/adplug/$n.c" -o $obj
 if($LASTEXITCODE){throw "Compile: $n"};$objects+=$obj
}
$obj='build/host/opl_opl060.o';& $cc @flags -c src/opl060.c -o $obj
if($LASTEXITCODE){throw 'Compile: opl060'};$objects+=$obj
foreach($n in @('opl_engine_test','opl_formats_test')){
 & $Compiler @flags -std=gnu++11 -fno-exceptions -fno-rtti "tests/$n.cpp" @objects -lm -o "build/host/$n.exe"
 if($LASTEXITCODE){throw "Link: $n"};& "./build/host/$n.exe"
 if($LASTEXITCODE){throw "Test: $n"}
}
$x68Flags=@($flags | Where-Object {$_ -ne '-O3'}) + @('-O3','-fno-strict-aliasing')
foreach($file in @('src/x68_ym.c','src/x68_oki.c','vendor/libvgm/emu/logging.c')) {
 $obj='build/host/x68_'+([IO.Path]::GetFileNameWithoutExtension($file))+'.o'
 & $cc @x68Flags -fno-strict-aliasing -c $file -o $obj
 if($LASTEXITCODE){throw "Compile: $file"};$objects+=$obj
}
& $Compiler @x68Flags -std=gnu++11 -fno-exceptions -fno-rtti -c src/x68_engine.cpp -o build/host/x68_engine.o
if($LASTEXITCODE){throw 'X68000 compile failed'}
$objects+='build/host/x68_engine.o'
$gme=@('Blip_Buffer','Classic_Emu','Data_Reader','Dual_Resampler','Fir_Resampler','Gme_File','M3u_Playlist','Multi_Buffer','Music_Emu','Sms_Apu','Vgm_Emu','Vgm_Emu_Impl','Ym2413_Emu','Ym2612_Emu','gme') | ForEach-Object {"vendor/gme/$_.cpp"}
& $Compiler @flags -std=gnu++11 -fno-exceptions -fno-rtti @gme src/engine.cpp src/song_engine.cpp tests/integration_test.cpp @objects -lm -o build/host/integration_test.exe
if($LASTEXITCODE){throw 'Integration link failed'}
& ./build/host/integration_test.exe
if($LASTEXITCODE){throw 'Integration tests failed'}

& $Compiler @flags -std=gnu++11 -fno-exceptions -fno-rtti @gme src/engine.cpp src/song_engine.cpp tests/x68_facade_test.cpp @objects -lm -o build/host/x68_facade_test.exe
if($LASTEXITCODE){throw 'X68000 facade link failed'}
& ./build/host/x68_facade_test.exe
if($LASTEXITCODE){throw 'X68000 facade test failed'}
& $Compiler @flags -std=gnu++11 -fno-exceptions -fno-rtti @gme src/engine.cpp src/song_engine.cpp tests/metadata_test.cpp @objects -lm -o build/host/metadata_test.exe
if($LASTEXITCODE){throw 'Metadata link failed'}
& ./build/host/metadata_test.exe
if($LASTEXITCODE){throw 'Metadata test failed'}
