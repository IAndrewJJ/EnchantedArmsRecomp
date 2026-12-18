# Cache entries contain absolute source, SDK and compiler paths. Never use
# a path from the old cache as the destination of a filesystem operation.
function Get-GameConfigureOptions {
    param([string]$ProjectRoot, [string]$BuildDirectory)
    $cache = Join-Path $BuildDirectory 'CMakeCache.txt'
    if (-not (Test-Path -LiteralPath $cache -PathType Leaf)) { return }
    $expected = @{
        CMAKE_HOME_DIRECTORY = $ProjectRoot.Replace('\', '/')
        CMAKE_CACHEFILE_DIR = $BuildDirectory.Replace('\', '/')
    }
    foreach ($line in [IO.File]::ReadAllLines($cache)) {
        if ($line -match '^(CMAKE_HOME_DIRECTORY|CMAKE_CACHEFILE_DIR):INTERNAL=(.*)$') {
            $key = $Matches[1]
            if ($Matches[2].Replace('\', '/') -ine $expected[$key]) { return '--fresh' }
            $expected.Remove($key)
        }
    }
    if ($expected.Count) { return '--fresh' }
}
