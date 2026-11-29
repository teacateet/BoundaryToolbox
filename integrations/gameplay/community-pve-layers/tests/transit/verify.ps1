param([Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
if(!(Get-Command cl.exe -ErrorAction SilentlyContinue)){
    $dev=Get-ChildItem 'C:/Program Files/Microsoft Visual Studio/2022/*/Common7/Tools/Launch-VsDevShell.ps1' -File|Select-Object -First 1
    if(!$dev){throw 'MSVC x64 required'}
    & $dev.FullName -Arch amd64 -HostArch amd64 -SkipAutomaticLocation|Out-Null
}
$case=Join-Path ([IO.Path]::GetFullPath($OutputDirectory)) ([guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory("$case/BrtInventory")
Copy-Item -LiteralPath "$PSScriptRoot/Client" -Destination $case -Recurse
Copy-Item -LiteralPath "$PSScriptRoot/../../TransitJournal.hpp" -Destination "$case/BrtInventory"
Copy-Item -LiteralPath "$PSScriptRoot/sequence.cpp" -Destination $case
Push-Location -LiteralPath $case
try {
    & cl.exe /nologo /std:c++20 /EHsc /utf-8 sequence.cpp
    if($LASTEXITCODE){throw 'Transit fixture compile failed'}
    & './sequence.exe'
    if($LASTEXITCODE){throw 'Transit fixture failed'}
    "PASS: $case"
} finally { Pop-Location }
