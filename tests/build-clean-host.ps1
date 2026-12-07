param([Parameter(Mandatory=$true)][string]$HostCompiler)
$ErrorActionPreference='Stop'
Set-Location (Split-Path $PSScriptRoot)
$env:PATH=(Split-Path $HostCompiler)+';'+$env:PATH
$cc=Join-Path (Split-Path $HostCompiler) gcc.exe
$dir='build/clean-host';New-Item -ItemType Directory -Force $dir | Out-Null
$flags=@('-O3','-fwrapv','-fno-strict-aliasing','-DNDEBUG','-DNO_GZCOMPRESS','-DMD_X68_FIXED_CORE=1','-DMD_NEO_FIXED_CORE=1','-DMD_OPL_FIXED_CORE=1','-DZ_HAVE_UNISTD_H','-DGME_TYPE_LIST=gme_vgm_type,gme_vgz_type','-DGME_DISABLE_STEREO_DEPTH=1','-DBLARGG_DISABLE_NOTHROW=','-Isrc','-Ivendor/gme','-Ivendor/zlib','-Ivendor/adplug','-Ivendor/libbinio')
$gme=@('Blip_Buffer','Classic_Emu','Data_Reader','Dual_Resampler','Fir_Resampler','Gme_File','Multi_Buffer','Music_Emu','Sms_Apu','Vgm_Emu','Vgm_Emu_Impl','Ym2413_Emu','Ym2612_Emu')
$cpp=@($gme|ForEach-Object {"vendor/gme/$_.cpp"})
$cpp+=@('vendor/adplug/d00.cpp','vendor/adplug/player.cpp','vendor/adplug/fprovide.cpp','vendor/adplug/rad2.cpp','vendor/adplug/hsc.cpp','vendor/libbinio/binio.cpp','vendor/libbinio/binfile.cpp','src/adplug_glue.cpp','src/opl_engine.cpp','src/vgm_opl.cpp','src/song_engine.cpp','src/x68_engine.cpp','src/engine.cpp','src/neo_engine.cpp')
$objects=@()
foreach($f in $cpp){$o="$dir/"+([IO.Path]::GetFileNameWithoutExtension($f))+'.o';& $HostCompiler @flags -std=gnu++11 -fno-exceptions -fno-rtti -c $f -o $o;if($LASTEXITCODE){throw $f};$objects+=$o}
$cfiles=@('vendor/adplug/debug.c','src/opl060.c','vendor/libvgm/emu/logging.c','src/x68c_ym.c','src/x68c_pcm.c','src/neo060.c','src/neo_ssg.c','vendor/libvgm/emu/cores/ymdeltat.c','vendor/libvgm/emu/panning.c')
$cfiles+=@('adler32','crc32','inflate','inftrees','inffast','zutil','gzclose','gzlib','gzread')|ForEach-Object {"vendor/zlib/$_.c"}
foreach($f in $cfiles){$o="$dir/"+([IO.Path]::GetFileNameWithoutExtension($f))+'.o';$extra=@();if($f -match 'neo060|neo_ssg|ymdeltat|panning'){$extra=@('-DNEO_NARROW','-DNEO_COMPACT','-DNEO_DATA_ALIGN','-DNEO_PCM_TABLES','-DNEO_PCM_ALIGN','-DNEO_MIX_FAST','-DNEO_DIV_SHIFT','-falign-functions=16','-falign-loops=16')}; & $cc @flags @extra -c $f -o $o;if($LASTEXITCODE){throw $f};$objects+=$o}
$objects|Set-Content "$dir/objects.txt"
foreach($test in @('neo_facade_test','x68_facade_test','scope_fragment_test','scope_queue_test')){
    # Production tests use only the selected cores; dual-core tests are unchanged.
    $source=[IO.File]::ReadAllText((Join-Path (Get-Location) "tests/$test.cpp")).Replace('"mame"','"claude060"').Replace('"jarek"','"claude060"')
    $file="$dir/$test.cpp";[IO.File]::WriteAllText((Join-Path (Get-Location) $file),$source)
    & $HostCompiler @flags -std=gnu++11 $file @objects -o "$dir/$test.exe";if($LASTEXITCODE){throw $test}
    & "./$dir/$test.exe";if($LASTEXITCODE){throw "Failed $test"}
}
$source=[IO.File]::ReadAllText((Join-Path (Get-Location) 'tests/neo_activity_test.cpp')).Replace('neo_core.h','neo060.h').Replace('neo_core_','neo060_').Replace('void*c=','Neo060*c=')
[IO.File]::WriteAllText((Join-Path (Get-Location) "$dir/neo_activity_selected.cpp"),$source)
& $HostCompiler @flags -std=gnu++11 "$dir/neo_activity_selected.cpp" @objects -lm -o "$dir/neo_activity_selected.exe"
if($LASTEXITCODE){throw 'Selected activity link'}
& "./$dir/neo_activity_selected.exe";if($LASTEXITCODE){throw 'Selected activity test'}
& $cc @flags tests/cleanup_zlib.c @objects -lstdc++ -lm -o "$dir/cleanup_zlib.exe"
if($LASTEXITCODE){throw 'Read-only zlib test link'}
& "./$dir/cleanup_zlib.exe";if($LASTEXITCODE){throw 'Read-only zlib test'}
& $HostCompiler @flags -std=gnu++11 tests/cleanup_pcm.cpp @objects -lm -o "$dir/cleanup_pcm.exe"
if($LASTEXITCODE){throw 'PCM fixture test link'}
& "./$dir/cleanup_pcm.exe" "$dir/cleanup-after.pcm";if($LASTEXITCODE){throw 'PCM fixture test'}
