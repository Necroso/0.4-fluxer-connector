-- fluxer_connector build configuration
--
-- Generates a Visual Studio solution on Windows and GNU Makefiles on Linux.
-- Both toolchains expose Debug/Release builds for x86 and x64. Third-party
-- source code lives under vendor/ and libcurl is built automatically before
-- the plugin by the platform-specific scripts under premake/.

-- ---------------------------------------------------------------------------
-- Workspace
-- ---------------------------------------------------------------------------

workspace "fluxer_connector"
    configurations { "Debug", "Release" }
    platforms { "x86", "x64" }

    -- Keep the generated solution in the repository root.
    location "."
    startproject "fluxer_connector"

-- ---------------------------------------------------------------------------
-- VC:MP native plugin
-- ---------------------------------------------------------------------------

project "fluxer_connector"
    kind "SharedLib"
    language "C++"
    cppdialect "C++17"

    -- Keep generated projects, intermediate files and final binaries separate.
    location "build/projects"
    targetdir "bin/%{cfg.system}/%{cfg.platform}/%{cfg.buildcfg}"
    objdir "build/obj/%{prj.name}/%{cfg.system}/%{cfg.platform}/%{cfg.buildcfg}"

    -- cJSON is compiled directly into the plugin. libcurl is compiled by the
    -- pre-build commands defined in the platform sections below.
    files {
        "include/**.h",
        "src/**.cpp",
        "vendor/cjson/**.h",
        "vendor/cjson/**.c"
    }

    includedirs {
        "include",
        "vendor/cjson",
        "vendor/curl/include"
    }

    -- Required by curl headers when linking the static library.
    defines "CURL_STATICLIB"

    -- cJSON is C source even though the plugin itself is C++17.
    filter "files:vendor/cjson/**.c"
        compileas "C"

    -- -----------------------------------------------------------------------
    -- Windows: static libcurl with the native Schannel TLS backend
    -- -----------------------------------------------------------------------

    filter "system:windows"
        systemversion "latest"
        characterset "MBCS"
        staticruntime "On"
        defines { "WIN32_LEAN_AND_MEAN", "NOMINMAX", "_CRT_SECURE_NO_WARNINGS" }
        links { "libcurl", "bcrypt", "advapi32", "crypt32", "secur32", "ws2_32", "iphlpapi", "normaliz" }

        -- Build and install the vendored curl for the active architecture and
        -- configuration before the plugin reaches its link step.
        prebuildcommands {
            'powershell -NoProfile -ExecutionPolicy Bypass -File "%{wks.location}/premake/build-curl.ps1" -Architecture "%{cfg.platform}" -Configuration "%{cfg.buildcfg}"'
        }
        libdirs "build/deps/curl/%{cfg.platform}/%{cfg.buildcfg}/install/lib"

    -- curl uses a distinct library filename in Debug builds on Windows.
    filter { "system:windows", "configurations:Debug" }
        links "libcurl-d"
        removelinks "libcurl"

    -- -----------------------------------------------------------------------
    -- Linux: static libcurl with OpenSSL as the TLS backend
    -- -----------------------------------------------------------------------

    filter "system:linux"
        pic "On"

        -- Prevent ELF symbol interposition with callbacks exported by other
        -- VC:MP plugins (notably SQHost2's OnInitServer and OnFrame).
        visibility "Hidden"

        -- Linux normally prefixes shared libraries with "lib". VC:MP plugins
        -- use the same base filename on both supported operating systems.
        targetprefix ""

        prebuildcommands {
            'bash "%{wks.location}/premake/build-curl.sh" "%{cfg.platform}" "%{cfg.buildcfg}"'
        }
        libdirs "build/deps/curl/%{cfg.platform}/%{cfg.buildcfg}/install/lib"
        links { "curl", "ssl", "crypto", "pthread", "dl" }

    -- -----------------------------------------------------------------------
    -- Architectures
    -- -----------------------------------------------------------------------

    filter "platforms:x86"
        architecture "x86"

    filter "platforms:x64"
        architecture "x86_64"

    -- -----------------------------------------------------------------------
    -- Configurations and artifact names
    -- -----------------------------------------------------------------------

    filter "configurations:Debug"
        defines { "DEBUG", "_DEBUG" }
        symbols "On"
        targetname "fluxer04dbg%{cfg.platform == 'x86' and '32' or '64'}"

    filter "configurations:Release"
        defines "NDEBUG"
        optimize "Speed"
        targetname "fluxer04rel%{cfg.platform == 'x86' and '32' or '64'}"

    -- Clear the active filter so future settings are not restricted to Release.
    filter {}