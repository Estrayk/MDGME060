param([string]$HostCompiler)
$ErrorActionPreference='Stop';Set-Location $PSScriptRoot
$root=Split-Path $PSScriptRoot;Set-Location $root
$cc=Join-Path (Split-Path $HostCompiler) 'gcc.exe';$cxx=$HostCompiler
$dir='build/host';New-Item -ItemType Directory -Force $dir | Out-Null
$flags=@('-O3','-fwrapv','-fno-strict-aliasing','-DNDEBUG','-DZ_HAVE_UNISTD_H','-DGME_TYPE_LIST=gme_vgm_type,gme_vgz_type','-DGME_DISABLE_STEREO_DEPTH=1','-DBLARGG_DISABLE_NOTHROW=','-Isrc','-Ivendor/gme','-Ivendor/zlib','-Ivendor/adplug','-Ivendor/libbinio')
$objects=@()
$gme=@('Blip_Buffer','Classic_Emu','Data_Reader','Dual_Resampler','Fir_Resampler','Gme_File','M3u_Playlist','Multi_Buffer','Music_Emu','Sms_Apu','Vgm_Emu','Vgm_Emu_Impl','Ym2413_Emu','Ym2612_Emu','gme')
$cpp=@($gme|ForEach-Object {"vendor/gme/$_.cpp"})
$cpp+=@('vendor/adplug/d00.cpp','vendor/adplug/player.cpp','vendor/adplug/fprovide.cpp','vendor/adplug/rad2.cpp','vendor/adplug/hsc.cpp','vendor/libbinio/binio.cpp','vendor/libbinio/binfile.cpp','src/adplug_glue.cpp','src/opl_engine.cpp','src/vgm_opl.cpp','src/song_engine.cpp','src/x68_engine.cpp','src/engine.cpp','src/neo_engine.cpp')
foreach($f in $cpp){$o="$dir/"+([IO.Path]::GetFileNameWithoutExtension($f))+'.o';& $cxx @flags -std=gnu++11 -fno-exceptions -fno-rtti -c $f -o $o;if($LASTEXITCODE){throw $f};$objects+=$o}
$cfiles=@('vendor/adplug/debug.c','vendor/adplug/fmopl.c','src/opl060.c','src/x68_ym.c','src/x68_oki.c','vendor/libvgm/emu/logging.c','src/x68c_ym.c','src/x68c_pcm.c','src/neo_core.c','src/neo060.c','src/neo_ssg.c','vendor/libvgm/emu/cores/ymdeltat.c','vendor/libvgm/emu/panning.c')
$cfiles+=@('adler32','crc32','inflate','inftrees','inffast','zutil','gzclose','gzlib','gzread','gzwrite','deflate','trees')|ForEach-Object {"vendor/zlib/$_.c"}
foreach($f in $cfiles){$o="$dir/"+([IO.Path]::GetFileNameWithoutExtension($f))+'.o';$extra=@();if($f -match 'neo_core|neo_ssg|ymdeltat|panning'){$extra=@('-DNEO_NARROW','-DNEO_COMPACT','-DNEO_DATA_ALIGN','-DNEO_PCM_TABLES','-DNEO_PCM_ALIGN','-DNEO_MIX_FAST','-DNEO_DIV_SHIFT','-falign-functions=16','-falign-loops=16')}
& $cc @flags @extra -c $f -o $o;if($LASTEXITCODE){throw $f};$objects+=$o}
$objects | Set-Content "$dir/objects.txt"
foreach($test in @('neo_facade_test','neo_activity_test','x68_facade_test','scope_fragment_test','scope_queue_test')){& $cxx @flags -std=gnu++11 "tests/$test.cpp" @objects -o "$dir/$test.exe";if($LASTEXITCODE){throw $test}; & "./$dir/$test.exe";if($LASTEXITCODE){throw "Failed $test"}}
