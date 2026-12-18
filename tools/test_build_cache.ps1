# Exercise relocation with a real CMake project and no game data.
$ErrorActionPreference = 'Stop'
. (Join-Path (Split-Path $PSScriptRoot -Parent) 'scripts/build-cache.ps1')
$fixture = Join-Path ([IO.Path]::GetTempPath()) ('ea-cache-' + [guid]::NewGuid().ToString('N'))
$source = Join-Path $fixture 'Game folder'
$build = Join-Path $source '.local/build/Release-spatial'
function Invoke-TestConfigure {
    $options = @(Get-GameConfigureOptions $source $build)
    & cmake @options -G Ninja -S $source -B $build
    if ($LASTEXITCODE) { throw 'Test configure failed' }
    & cmake --build $build
    if ($LASTEXITCODE) { throw 'Test build failed' }
    if (Get-GameConfigureOptions $source $build) { throw 'Valid cache discarded' }
}
try {
    New-Item -ItemType Directory -Path $source | Out-Null
    Set-Content -LiteralPath (Join-Path $source 'CMakeLists.txt') -Encoding ASCII -Value @'
cmake_minimum_required(VERSION 3.25)
project(portable NONE)
add_custom_target(probe ALL COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_BINARY_DIR}/ok")
'@
    if (Get-GameConfigureOptions $source $build) { throw 'New build treated as moved' }
    Invoke-TestConfigure
    $moved = Join-Path $fixture 'Moved game'
    [IO.Directory]::Move($source, $moved)
    $source = $moved
    $build = Join-Path $source '.local/build/Release-spatial'
    $cache = Join-Path $build 'CMakeCache.txt'
    if ((Get-GameConfigureOptions $source $build) -ne '--fresh') { throw 'Moved cache reused' }
    Invoke-TestConfigure
    $text = [IO.File]::ReadAllText($cache)
    $drive = if ($source -like 'E:*') { 'F:' } else { 'E:' }
    foreach ($key in 'CMAKE_CACHEFILE_DIR', 'CMAKE_HOME_DIRECTORY') {
        $pattern = '(' + $key + ':INTERNAL=)[a-z]:'
        [IO.File]::WriteAllText($cache, ($text -replace $pattern, ('$1' + $drive)))
        if ((Get-GameConfigureOptions $source $build) -ne '--fresh') { throw "Missed $key drive change" }
        Invoke-TestConfigure
    }
    if (-not (Test-Path -LiteralPath (Join-Path $build 'ok'))) { throw 'Build never ran' }
    Write-Output 'Portable build cache checks passed.'
} finally {
    $resolved = [IO.Path]::GetFullPath($fixture)
    if ([IO.Path]::GetDirectoryName($resolved) -eq [IO.Path]::GetTempPath().TrimEnd('\', '/') -and
        [IO.Path]::GetFileName($resolved) -match '^ea-cache-[0-9a-f]{32}$' -and
        (Test-Path -LiteralPath $resolved)) {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
