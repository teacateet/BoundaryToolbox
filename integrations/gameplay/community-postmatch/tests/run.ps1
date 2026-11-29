param([Parameter(Mandatory)][string]$BuildDirectory)
$ErrorActionPreference = 'Stop'
$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$source = Join-Path $build 'source/ProjectReboundMainDLL'
& 'C:/Program Files/Microsoft Visual Studio/2022/BuildTools/Common7/Tools/Launch-VsDevShell.ps1' -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Push-Location $build
try {
    & cl /utf-8 /nologo /std:c++latest /O1 /Gy /Gw /EHsc /bigobj /w /MD /DUNICODE /D_UNICODE "/I$source" "$PSScriptRoot/postmatch.cpp" "$PSScriptRoot/server-stubs.cpp" "$source/Server/Backend.cpp" /Fe:postmatch-test.exe /link /OPT:REF
    if ($LASTEXITCODE) { throw "MSVC failed: $LASTEXITCODE" }
    node "$PSScriptRoot/http.test.cjs" "$build/postmatch-test.exe"
    if ($LASTEXITCODE) { throw "Lifecycle test failed: $LASTEXITCODE" }
} finally { Pop-Location }
