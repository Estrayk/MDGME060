param([string]$Compiler)
$ErrorActionPreference='Stop'
Set-Location (Split-Path $PSScriptRoot)
New-Item -ItemType Directory -Force build/host | Out-Null
$cc=Join-Path (Split-Path $Compiler) gcc.exe
$env:PATH=(Split-Path $Compiler)+';'+$env:PATH
$flags=@('-O3','-fwrapv','-fno-strict-aliasing','-DNDEBUG','-DZ_HAVE_UNISTD_H','-Isrc','-Ivendor/zlib')
$objects=@()
$files=@('src/x68_ym.c','src/x68_oki.c','vendor/libvgm/emu/logging.c','src/x68c_ym.c','src/x68c_pcm.c')
$files+=@('adler32','crc32','inflate','inftrees','inffast','zutil','gzclose','gzlib','gzread','gzwrite','deflate','trees')|ForEach-Object {"vendor/zlib/$_.c"}
foreach($file in $files){$obj='build/host/'+([IO.Path]::GetFileNameWithoutExtension($file))+'.o';& $cc @flags -c $file -o $obj;if($LASTEXITCODE){throw "Compile: $file"};$objects+=$obj}
& $Compiler @flags -std=gnu++11 -fno-exceptions -fno-rtti src/x68_engine.cpp tests/x68_test.cpp @objects -lm -o build/host/x68_test.exe
if($LASTEXITCODE){throw 'Host link failed'}
& ./build/host/x68_test.exe
if($LASTEXITCODE){throw 'Host tests failed'}
# claude060 X68000 cores: bit-exact against jarek (core level, then whole engine)
& $cc @flags tests/x68c_compare.c build/host/x68_ym.o build/host/x68_oki.o build/host/logging.o build/host/x68c_ym.o build/host/x68c_pcm.o -lm -o build/host/x68c_compare.exe
if($LASTEXITCODE){throw 'x68c_compare link failed'}
& ./build/host/x68c_compare.exe 2000
if($LASTEXITCODE){throw 'claude060 core differs from jarek'}
& $Compiler @flags -std=gnu++11 -fno-exceptions -fno-rtti src/x68_engine.cpp tests/x68c_engine_compare.cpp @objects -lm -o build/host/x68c_engine_compare.exe
if($LASTEXITCODE){throw 'x68c_engine_compare link failed'}
& ./build/host/x68c_engine_compare.exe 200
if($LASTEXITCODE){throw 'claude060 engine output differs from jarek'}
