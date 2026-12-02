param(
    [Parameter(Mandatory=$true)][string]$Compiler,
    [Parameter(Mandatory=$true)][string]$Include,
    [Parameter(Mandatory=$true)][string]$Libraries,
    [Parameter(Mandatory=$true)][string]$Output,
    [switch]$Fixture
)
$ErrorActionPreference='Stop'
$project=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$target=[IO.Path]::GetFullPath($Output)
$directory=Split-Path -Parent $target
New-Item -ItemType Directory -Force -Path $directory | Out-Null
$env:INCLUDE=$Include
$env:LIB=$Libraries
$env:PATH=(Split-Path -Parent $Compiler)+';'+$env:PATH
$source=if ($Fixture) { "$project/tools/rainmeter_x86_fixture.cpp" } else { "$project/tools/rainmeter_capture.cpp" }
$exports=@('/EXPORT:Initialize','/EXPORT:Update','/EXPORT:Reload')
if ($Fixture) { $exports+='/EXPORT:GetString' }
& $Compiler /nologo /std:c++17 /MT /EHsc /O2 /LD /I "$project/config/src" $source "/Fo$directory/capture-x86.obj" "/Fe$target" /link user32.lib gdi32.lib dwmapi.lib @exports
if ($LASTEXITCODE) { throw 'Cannot build the x86 Rainmeter capture bridge' }
# Refuse an accidentally selected x64 compiler.
$bytes=[IO.File]::ReadAllBytes($target)
$pe=[BitConverter]::ToInt32($bytes,60)
if ([BitConverter]::ToUInt16($bytes,$pe+4) -ne 0x14c) { throw 'The Rainmeter x86 bridge has the wrong architecture' }
