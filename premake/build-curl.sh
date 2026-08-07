#!/usr/bin/env bash
set -euo pipefail

architecture="${1:-}"
configuration="${2:-}"

case "$architecture" in
    x86)
        cmake_arch_flags="-m32"
        openssl_library_dir="/usr/lib/i386-linux-gnu"
        ;;
    x64)
        cmake_arch_flags="-m64"
        openssl_library_dir="/usr/lib/x86_64-linux-gnu"
        ;;
    *) echo "Unsupported architecture: $architecture" >&2; exit 1 ;;
esac

case "$configuration" in
    Debug|Release) ;;
    *) echo "Unsupported configuration: $configuration" >&2; exit 1 ;;
esac

project_path="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source_path="$project_path/vendor/curl"
dependency_path="$project_path/build/deps/curl/$architecture/$configuration"
build_path="$dependency_path/cmake"
install_path="$dependency_path/install"

if [[ ! -f "$source_path/CMakeLists.txt" ]]; then
    echo "Vendored curl source was not found at $source_path" >&2
    exit 1
fi

cmake -S "$source_path" -B "$build_path" \
    -DCMAKE_BUILD_TYPE="$configuration" \
    -DCMAKE_C_FLAGS="$cmake_arch_flags" \
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
    -DCMAKE_INSTALL_LIBDIR=lib \
    -DCMAKE_INSTALL_PREFIX="$install_path" \
    -DBUILD_SHARED_LIBS=OFF \
    -DBUILD_CURL_EXE=OFF \
    -DBUILD_EXAMPLES=OFF \
    -DBUILD_TESTING=OFF \
    -DBUILD_LIBCURL_DOCS=OFF \
    -DBUILD_MISC_DOCS=OFF \
    -DENABLE_CURL_MANUAL=OFF \
    -DCMAKE_DISABLE_FIND_PACKAGE_Perl=TRUE \
    -DCURL_USE_OPENSSL=ON \
    -DOPENSSL_INCLUDE_DIR=/usr/include \
    -DOPENSSL_SSL_LIBRARY="$openssl_library_dir/libssl.so" \
    -DOPENSSL_CRYPTO_LIBRARY="$openssl_library_dir/libcrypto.so" \
    -DCURL_DISABLE_WEBSOCKETS=OFF \
    -DCURL_DISABLE_LDAP=ON \
    -DCURL_DISABLE_LDAPS=ON \
    -DCURL_ZLIB=OFF \
    -DCURL_BROTLI=OFF \
    -DCURL_ZSTD=OFF \
    -DCURL_USE_LIBPSL=OFF \
    -DUSE_NGHTTP2=OFF \
    -DUSE_NGTCP2=OFF \
    -DUSE_LIBIDN2=OFF \
    -DCURL_USE_LIBSSH2=OFF

cmake --build "$build_path" --parallel --target libcurl_static
cmake --install "$build_path"

echo "[FLUXER BUILD] Static libcurl ready: $architecture $configuration"
