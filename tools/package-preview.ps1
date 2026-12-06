#requires -Version 7.0
[CmdletBinding()]
param([string]$OutputDirectory, [string]$Executable, [string]$GameplayComponent, [string]$OfflineDirectory)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
if (!$Executable) { $Executable = Join-Path $root 'target/release/BRT.exe' }
$exe = Get-Item -LiteralPath $Executable
$info = $exe.VersionInfo
if ($info.ProductName -cne 'Boundary Resurrection Toolkit' -or $info.OriginalFilename -cne 'BRT.exe') { throw 'Unexpected Windows product metadata' }
$version = [version]::Parse($info.ProductVersion).ToString()
. (Join-Path $PSScriptRoot 'preview-freeze.ps1')
Assert-PreviewVersionAvailable (Join-Path $root 'target') $version $exe.FullName
$guideSource = Join-Path $root 'docs/PLAYER_GUIDE.md'
Assert-PreviewDownloadLinks $version (Get-Content -LiteralPath (Join-Path $root 'README.md') -Raw -Encoding utf8) (Get-Content -LiteralPath $guideSource -Raw -Encoding utf8)
if (!$OutputDirectory) { $OutputDirectory = Join-Path $root 'target/player-preview' }
$out = [IO.Directory]::CreateDirectory($OutputDirectory).FullName
$zipPath = Join-Path $out "BRT-$version-preview-win64.zip"
if (Test-Path -LiteralPath $zipPath) { throw "已有同名玩家包：$zipPath。请保留它，使用新目录打包。" }
$guide = 'BRT-玩家安装指南.html'
$guidePath = Join-Path $out $guide
$body = (ConvertFrom-Markdown -LiteralPath $guideSource).Html
if ($version -in '19.20.43','19.20.44','19.20.45','19.20.46','19.20.47','19.20.48','19.20.49','19.20.50','19.20.51','19.20.52','19.20.53','19.20.54','19.20.55','19.20.56','19.20.57','19.20.58','19.20.59','19.20.60','19.20.61','19.20.62','19.20.63','19.20.64','19.20.65','19.20.66','19.20.67','19.20.68','19.20.69','19.20.70') {
    # 下列联机章节来自尚未合并的上一轮草稿；候选包只展示与实装一致的房间契约。
    $lines=Get-Content -LiteralPath $guideSource -Encoding utf8
    $guideLines=$lines | Where-Object { $_ -notmatch '若手动关闭高级设置里的「无网卡模式」' }
    $network=Get-Content -Raw -LiteralPath (Join-Path $root 'docs/BRT-ROOM-DIRECTORY.md') -Encoding utf8
    $body=(ConvertFrom-Markdown -InputObject (($guideLines -join "`n")+"`n`n"+$network)).Html
}
if ($version -eq '19.20.45') {
    # 本地候选随包提供说明；不把尚未发布的远端地址当作玩家下载入口。
    $candidateGuide = (($guideLines -join "`n") + "`n`n" + $network).Replace(
        "[下载 Windows x64 玩家包](https://github.com/teacateet/BoundaryToolbox/releases/download/v$version/BRT-$version-preview-win64.zip)",
        "[查看随包更新日志](BRT-$version-更新日志.md)")
    $body = (ConvertFrom-Markdown -InputObject $candidateGuide).Html
}
$template = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'player-guide.template.html') -Raw -Encoding utf8
if (!$template.Contains('<!--GUIDE-->') -or !$body.Contains('<table>')) { throw 'Unexpected player guide markup' }
[IO.File]::WriteAllText($guidePath, $template.Replace('<!--GUIDE-->', $body), [Text.UTF8Encoding]::new($false))
$files = [ordered]@{'BRT.exe' = $exe.FullName; $guide = $guidePath}
if ([version]$version -ge [version]'19.20.35') {
    $label, $sha = switch ($version) {
        '19.20.35' { 'live39', '6982f63b4542429157b3a48f99bf2daa38cf7616d3dc47e1381817f221c1a30e' }
        '19.20.36' { 'live40', '0c18c5bfc9d923be2bf6162e68ddc70f014eb0a79e4eec7a37f91bef9b860941' }
        '19.20.37' { 'live41', 'b6195bf1a68e6ffe005888baf22dd12f91c4c8938e69de48702160dcad4b2bc0' }
        '19.20.38' { 'live42', 'd679ad4f972b8a974a3dafb2e23d72076b14bbfa25448e203f1f0e92a3899c05' }
        '19.20.39' { 'live43', 'dbacaf4a67fd953c90864df4b0205edb4c58b52784a9b028bc930a54017f6711' }
        '19.20.40' { 'live44-radar', '40780fd95da980868e15ba8f6af898206ea67f6d66561c3f29a7097ef7673104' }
        '19.20.41' { 'live45', 'aac377cf254d20793b165ba66213cc06caaf0dae300e22688b0c265fce9a3506' }
        '19.20.42' { 'live46', '99358bf3bf67d46095406ab72e0007b27d55529e6962f9b8eca37aa77d02222f' }
        '19.20.43' { 'live47', 'e4f480c54a6f792e1b40eb7e61b642c89e7e755d6b78c448b9a2ec042465c63c' }
        '19.20.44' { 'live47', 'e4f480c54a6f792e1b40eb7e61b642c89e7e755d6b78c448b9a2ec042465c63c' }
        '19.20.45' { 'live48', '97eb975377657151406c74ff9a7110ac613ad60402dac6ce76229e734bea7f4e' }
        '19.20.46' { 'live49', '93f7caf065c04f98b2646e0633e16ff3243938eb692b4b52cd6cbbdc0723512c' }
        '19.20.47' { 'live50', '7d1edf74c0868efa42a32505220c2169fd2081b17abaa9152acd4348adc19fe6' }
        '19.20.48' { 'live51', '34ad2c934de604acb265a1ec2b513071dada7ba91d5859196dc1d4ce4dce97a5' }
        '19.20.49' { 'live52', '2cb2456cfba8a936212ac89e52e4c5c426bba295128e85f187a4b98e0b03b047' }
        { $_ -in '19.20.69','19.20.70' } { 'live69', 'eac6f1faf51d2dc53b0a1810b5ba10cbc179d608155cc9c14f2910342ec47c2b' }
        { $_ -in '19.20.67','19.20.68' } { 'live68', '9965ed2cf183d7a5c18928d92d20c76ed75cacacae352f3ca76160475b292b29' }
        { $_ -in '19.20.64','19.20.65','19.20.66' } { 'live67', '89a542afa5a37399a44da96fe3a8b3313aec6e1c8bd2bffcf1f98b124c9cc7c3' }
        '19.20.63' { 'live66', 'b03484a5ed1aeea9dea2e2899ebb84e2550f33da955766d944b6a4ba8219dd29' }
        '19.20.62' { 'live65', '1b2ec727fe989e8410678ef09f0585504a5964ef0bac30799b2540d3d9976e89' }
        '19.20.61' { 'live64', '80ce884079af7bf6f1b07d817c2b305ed0cc399ecd4a017de6a6568559960994' }
        '19.20.60' { 'live63', '3aaabf448c401416333e9f670cfea6687ee2ec33dc09325cc8e0129f80a2879e' }
        '19.20.59' { 'live62', '55b331ad9ef6bbea882cb99ac72eb6c1a35b497e000f950c5201d69f99267cfd' }
        '19.20.58' { 'live61', 'e326fb4b7914d18930c1e49235106189b40fedb2e46f112680bc45ac05df18f8' }
        '19.20.57' { 'live60', 'd0c3bc37db7e7ff45244e5357a2e2108d353eee991603e45c0a6aa7f9ef3ca5f' }
        '19.20.56' { 'live59', '943bee937c6407a889c4c29c473ff8ad4a457262fafce79077013a8a42146b84' }
        '19.20.55' { 'live58', 'b890139bb0100dc74899613bdfc94c8e82c91e0f588bee3287b9e114095aa079' }
        '19.20.54' { 'live57', '3e1c873d07110b464cd7fc6a720e449f93d7b57e1e8915970d4d6072babe6198' }
        '19.20.53' { 'live56', 'e64f587a19d20935de87619cea96fee3266b1cce5f398b48eda32890ae6ab03c' }
        '19.20.52' { 'live55', 'b1c2e4442adcb3c96f6ac321a722b33cf07fff8b890ee88760083c843ece2fe6' }
        '19.20.51' { 'live54', 'dacc2b0b8927096f3110370c185bffcd6236d81672459d6682414e0727f51669' }
        '19.20.50' { 'live53', 'bdb3cfcd7e9fb7c82ef89ca3ebbe6993cc5f3a763db9032587570656833dc29b' }
        default { throw 'Unpinned player component version' }
    }
    if (!$GameplayComponent -or (Get-FileHash -LiteralPath $GameplayComponent).Hash -ne $sha) {
        throw 'Player release requires the verified distributable gameplay component.'
    }
    $files["components/gameplay/$label/Payload.dll"] = (Resolve-Path -LiteralPath $GameplayComponent).Path
}
if ($version -in '19.20.41','19.20.42','19.20.43','19.20.44','19.20.45','19.20.46','19.20.47','19.20.48','19.20.49','19.20.50','19.20.51','19.20.52','19.20.53','19.20.54','19.20.55','19.20.56','19.20.57','19.20.58','19.20.59','19.20.60','19.20.61','19.20.62','19.20.63','19.20.64','19.20.65','19.20.66','19.20.67','19.20.68','19.20.69','19.20.70'){
    if (!$OfflineDirectory) {throw 'Use prepare-offline-deps.ps1 and specify its output directory.'}
    foreach($pin in Get-Content -LiteralPath (Join-Path $PSScriptRoot 'offline-components.sha256')){
        if ($pin -cnotmatch '^([a-f0-9]{64})  (base|server|node)\.zip$'){throw 'Invalid offline dependency pin'}
        $expected=$Matches[1];$name=$Matches[2]+'.zip';$path=Join-Path $OfflineDirectory $name
        if ((Get-FileHash -LiteralPath $path).Hash -ine $expected){throw "Incorrect offline dependency: $name"}
        $files.Add("components/offline/$name",(Resolve-Path -LiteralPath $path).Path)
    }
}
$files['components/SOURCES.txt'] = Join-Path $root 'tools/component-sources.txt'
$files['components/vnt-LICENSE.txt'] = Join-Path $root 'vendor/vnt/LICENSE'
$files['components/fixed-server/local-pve-host.cjs'] = Join-Path $root 'integrations/fixed-server/local-pve-host.cjs'
$files['components/native-menu/bot-mode-catalog.json'] = Join-Path $root 'integrations/native-menu/bot-mode-catalog.json'
foreach ($rel in @('profile-runtime/release-084-LICENSE.txt','profile-runtime/release-084-code.json.gz','profile-runtime/prepare.cjs','profile-runtime/release-084.patch','profile-runtime/rest-role-key.patch','profile-runtime/pack-release.cjs','loadout/deploy.cjs','loadout/projection.cjs','loadout/native-role-write.patch','match-ui/role-read-case.patch','native-menu/native-menu.cjs','native-menu/playlist.patch')) {
    $files["components/$rel"] = Join-Path $root "integrations/$rel"
}
$files['components/loadout/native-equip-appearance.patch'] = Join-Path $root 'integrations/loadout/native-equip-appearance.patch'
if ($version -in '19.20.47','19.20.48','19.20.49','19.20.50','19.20.51','19.20.52') { $files['components/loadout/trial-weapons.cjs'] = Join-Path $root 'integrations/loadout/trial-weapons.cjs' }
foreach ($name in @('legacy-client.cjs','legacy-client.patch')) { $files["components/loadout/$name"] = Join-Path $root "integrations/loadout/$name" }
foreach ($name in @('probe-secondary.patch','retail-weapon-defaults.patch','retail-role-weapons.patch','retail-equipment-defaults.patch','room-spawn.patch','room-spawn.cjs','spawn-parts.cjs','receiver-main.json','role-paint-scope.cjs','role-paint-scopes.json','room-spawn-client.cjs')) {
    $files["components/loadout/$name"] = Join-Path $root "integrations/loadout/$name"
}
foreach ($name in @('session-progress.cjs','session-progress.patch','ready-room.cjs','ready-room.patch','region-catalog.patch','region-qos.patch','local-ticket.patch','menu-trace.cjs')) {
    $files["components/native-menu/$name"] = Join-Path $root "integrations/native-menu/$name"
}
if ($version -in '19.20.43','19.20.44','19.20.45','19.20.46','19.20.47','19.20.48','19.20.49','19.20.50','19.20.51','19.20.52','19.20.53','19.20.54','19.20.55','19.20.56','19.20.57','19.20.58','19.20.59','19.20.60','19.20.61','19.20.62','19.20.63','19.20.64','19.20.65','19.20.66','19.20.67','19.20.68','19.20.69','19.20.70') { $files['工具箱联机说明.md'] = Join-Path $root 'docs/BRT-ROOM-DIRECTORY.md' }
if ($version -in "19.20.44","19.20.45","19.20.46","19.20.47","19.20.48","19.20.49","19.20.50","19.20.51","19.20.52","19.20.53","19.20.54","19.20.55","19.20.56","19.20.57","19.20.58","19.20.59","19.20.60","19.20.61","19.20.62","19.20.63","19.20.64","19.20.65","19.20.66","19.20.67","19.20.68","19.20.69","19.20.70") { $files["BRT-$version-更新日志.md"] = Join-Path $root "docs/BRT-$version.md" }
$manifest = Join-Path $out 'SHA256SUMS.txt'
$files['components/party-match/party-lobby.cjs'] = Join-Path $root 'integrations/party-match/party-lobby.cjs'
$lines = foreach ($item in $files.GetEnumerator()) { '{0}  {1}' -f (Get-FileHash -LiteralPath $item.Value).Hash.ToLowerInvariant(), $item.Key }
[IO.File]::WriteAllLines($manifest, [string[]]$lines, [Text.UTF8Encoding]::new($false))
$files['SHA256SUMS.txt'] = $manifest
$temp = Join-Path $out ([Guid]::NewGuid().ToString('N') + '.zip')
try {
    $zip = [IO.Compression.ZipFile]::Open($temp, [IO.Compression.ZipArchiveMode]::Create)
    try { foreach ($item in $files.GetEnumerator()) { [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $item.Value, $item.Key, [IO.Compression.CompressionLevel]::Optimal) } } finally { $zip.Dispose() }
    $zip = [IO.Compression.ZipFile]::OpenRead($temp)
    try {
        if ($zip.Entries.Count -ne $files.Count) { throw 'Unexpected archive contents' }
        foreach ($item in $files.GetEnumerator()) {
            $entry = $zip.GetEntry($item.Key)
            $stream = $entry.Open()
            try { $sha = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($stream)) } finally { $stream.Dispose() }
            if ($sha -ne (Get-FileHash -LiteralPath $item.Value).Hash) { throw "Archive checksum mismatch: $($item.Key)" }
        }
    } finally { $zip.Dispose() }
    [IO.File]::Move($temp, $zipPath, $false)
} finally { if ([IO.File]::Exists($temp)) { [IO.File]::Delete($temp) } }
Get-FileHash -LiteralPath $zipPath | Select-Object Path,Hash
