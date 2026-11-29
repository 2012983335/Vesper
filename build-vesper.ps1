$ErrorActionPreference = 'Stop'
$env:TEMP = Join-Path $PSScriptRoot '.tmp'
$env:TMP = $env:TEMP
$env:npm_config_cache = Join-Path $PSScriptRoot '.npm-cache'
New-Item -ItemType Directory -Force -Path $env:TEMP | Out-Null
$toolchain = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../.build/animelogon-toolchain'))
$msvcRoot = Join-Path $toolchain 'msvc'
$vc = Get-ChildItem -LiteralPath "$msvcRoot/VC/Tools/MSVC" -Directory | Select-Object -First 1
$sdk = Get-ChildItem -LiteralPath "$msvcRoot/Windows Kits/10/bin" -Directory | Where-Object Name -match '^10\.' | Select-Object -First 1
if (!$vc -or !$sdk) { throw 'The portable MSVC compiler and Windows SDK are required.' }
$sdkRoot = "$msvcRoot/Windows Kits/10"
$env:PATH = "$($vc.FullName)/bin/Hostx64/x64;$sdkRoot/bin/$($sdk.Name)/x64;$toolchain/python-tools/cmake/data/bin;$toolchain/python-tools/bin;$toolchain/bin;$env:PATH"
$env:INCLUDE = "$($vc.FullName)/include;$sdkRoot/Include/$($sdk.Name)/ucrt;$sdkRoot/Include/$($sdk.Name)/shared;$sdkRoot/Include/$($sdk.Name)/um;$sdkRoot/Include/$($sdk.Name)/winrt;$sdkRoot/Include/$($sdk.Name)/cppwinrt"
$env:LIB = "$($vc.FullName)/lib/x64;$sdkRoot/Lib/$($sdk.Name)/ucrt/x64;$sdkRoot/Lib/$($sdk.Name)/um/x64"
$env:WindowsSdkDir = "$sdkRoot/"
$env:WindowsSdkVerBinPath = "$sdkRoot/bin/$($sdk.Name)/"
Push-Location $PSScriptRoot
try {
    cmake -S . -B build/custom -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TRY_COMPILE_CONFIGURATION=Release -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded -DCMAKE_CXX_COMPILER=cl -DANIMELOGON_VERSION_SUFFIX=-preview.6 -DANIMELOGON_BUILD=6 -DBUILD_TESTING=OFF
    if ($LASTEXITCODE) { throw 'CMake configuration failed.' }
    cmake --build build/custom --parallel 6
    if ($LASTEXITCODE) { throw 'C++ build failed.' }
} finally { Pop-Location }
