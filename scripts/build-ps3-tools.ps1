# Compile the local Windows Media helper with the installed build tools.
param(
    [Parameter(Mandatory=$true)][string]$PreviewRoot,
    [Parameter(Mandatory=$true)][string]$Ffmpeg
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $PreviewRoot).Path
if (!(Test-Path -LiteralPath (Join-Path $root 'enchantedarmsrecomp_manifest.toml')) -or
    !(Test-Path -LiteralPath (Join-Path $root '.local/game/default.xex'))) {
    throw 'Build the Xbox game before importing PS3 content.'
}
$expected = '2ce797a0f88d7f067180338fb227f7b1928ea727bd9a4d7a1d022f7c52af71a3'
if ((Get-FileHash -LiteralPath $Ffmpeg -Algorithm SHA256).Hash -ne $expected) {
    throw 'Expected the Windows x64 FFmpeg 7.1 executable from imageio-ffmpeg 0.6.0.'
}
. (Join-Path $PSScriptRoot 'environment.ps1')
$tools = Join-Path $root '.local/ps3-tools'
New-Item -ItemType Directory -Path $tools -Force | Out-Null
$encoder = Join-Path $tools 'encode.exe'
$source = Join-Path (Split-Path $PSScriptRoot -Parent) 'tools/ps3_movie.cpp'
& clang++ -std=c++17 -O2 -fuse-ld=lld -Wno-pragma-pack $source -o $encoder -lwmvcore -lole32 -luuid
if ($LASTEXITCODE -ne 0) { throw 'Could not build the Windows Media encoder.' }
& $encoder
if ($LASTEXITCODE -ne 0) { throw 'Windows Media codec initialization failed.' }
$decoder = Join-Path $tools 'ffmpeg.exe'
if ((Resolve-Path -LiteralPath $Ffmpeg).Path -ne $decoder) {
    Copy-Item -LiteralPath $Ffmpeg -Destination $decoder -Force
}
if ((Get-FileHash -LiteralPath $decoder).Hash -ne $expected) { throw 'Decoder copy failed verification.' }
