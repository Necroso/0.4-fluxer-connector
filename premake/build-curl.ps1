param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('x86', 'x64')]
    [string]$Architecture,

    [Parameter(Mandatory = $true)]
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration
)

$ErrorActionPreference = 'Stop'

$projectPath = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$sourcePath = Join-Path $projectPath 'vendor\curl'
$dependencyPath = Join-Path $projectPath "build\deps\curl\$Architecture\$Configuration"
$buildPath = Join-Path $dependencyPath 'cmake'
$installPath = Join-Path $dependencyPath 'install'
$cmakeArchitecture = if ($Architecture -eq 'x86') { 'Win32' } else { 'x64' }

if (-not (Test-Path -LiteralPath (Join-Path $sourcePath 'CMakeLists.txt'))) {
    throw "Vendored curl source was not found at $sourcePath"
}

& cmake -S $sourcePath -B $buildPath -A $cmakeArchitecture `
    -DBUILD_SHARED_LIBS=OFF `
    -DBUILD_CURL_EXE=OFF `
    -DBUILD_EXAMPLES=OFF `
    -DBUILD_TESTING=OFF `
    -DBUILD_LIBCURL_DOCS=OFF `
    -DBUILD_MISC_DOCS=OFF `
    -DENABLE_CURL_MANUAL=OFF `
    -DCMAKE_DISABLE_FIND_PACKAGE_Perl=TRUE `
    -DCURL_USE_SCHANNEL=ON `
    -DCURL_USE_OPENSSL=OFF `
    -DCURL_DISABLE_WEBSOCKETS=OFF `
    -DCURL_DISABLE_LDAP=ON `
    -DCURL_DISABLE_LDAPS=ON `
    -DCURL_ZLIB=OFF `
    -DCURL_BROTLI=OFF `
    -DCURL_ZSTD=OFF `
    -DCURL_USE_LIBPSL=OFF `
    -DUSE_NGHTTP2=OFF `
    -DUSE_NGTCP2=OFF `
    -DUSE_LIBIDN2=OFF `
    -DCURL_USE_LIBSSH2=OFF `
    -DCMAKE_MSVC_RUNTIME_LIBRARY="MultiThreaded`$<`$<CONFIG:Debug>:Debug>"
if ($LASTEXITCODE -ne 0) { throw "curl CMake configuration failed with exit code $LASTEXITCODE" }

& cmake --build $buildPath --config $Configuration --target libcurl_static --parallel
if ($LASTEXITCODE -ne 0) { throw "curl build failed with exit code $LASTEXITCODE" }

& cmake --install $buildPath --config $Configuration --prefix $installPath
if ($LASTEXITCODE -ne 0) { throw "curl installation failed with exit code $LASTEXITCODE" }

Write-Host "[FLUXER BUILD] Static libcurl ready: $Architecture $Configuration" -ForegroundColor Cyan
