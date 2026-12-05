#requires -Version 7.0
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Archive, [Parameter(Mandatory)][string]$RetailWin64,
      [Parameter(Mandatory)][string]$EvidenceRoot, [string[]]$PreviousPlayerArchive)
$ErrorActionPreference = 'Stop'
$run = Join-Path ([IO.Directory]::CreateDirectory($EvidenceRoot).FullName) ([guid]::NewGuid().ToString('N'))
$player = Join-Path $run 'unpacked'
$target = Join-Path $run 'QA 游戏目录/ProjectBoundary/Binaries/Win64'
$ship = 'ProjectBoundarySteam-Win64-Shipping.exe'
$expected = 'eac6f1faf51d2dc53b0a1810b5ba10cbc179d608155cc9c14f2910342ec47c2b'
function Digest([string]$path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() }
function Check([bool]$condition, [string]$message) { if (!$condition) { throw $message } }
function Install([string]$label, [bool]$success, [string]$message, [string]$confirmedSha) {
    $stdout = Join-Path $run "$label.out"
    $stderr = Join-Path $run "$label.err"
    $noUpstream=@{HTTPS_PROXY='http://127.0.0.1:1';HTTP_PROXY='http://127.0.0.1:1';ALL_PROXY='http://127.0.0.1:1';NO_PROXY=''}
    $arguments = @('--install-community', ('"' + $target + '"'))
    if ($confirmedSha) { $arguments += @('--replace-payload-sha256', $confirmedSha) }
    $proc = Start-Process -FilePath (Join-Path $player 'BRT.exe') -ArgumentList $arguments -WorkingDirectory $player -Environment $noUpstream -WindowStyle Hidden -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    if (!$proc.WaitForExit(720000)) { $proc.Kill(); throw "Installer timeout: $label" }
    $output = [IO.File]::ReadAllText($stdout) + [IO.File]::ReadAllText($stderr)
    Check (($proc.ExitCode -eq 0) -eq $success) "Unexpected installer exit: $label $output"
    Check ($output.Contains($message)) "Missing installer result: $label $output"
    Write-Output "$label [exit=$($proc.ExitCode)] : BRT.exe $($arguments -join ' ')"
    Write-Output $output.Trim()
}
[void][IO.Directory]::CreateDirectory($target)
[IO.Compression.ZipFile]::ExtractToDirectory((Resolve-Path -LiteralPath $Archive).Path, $player)
# 不操作 Steam 原目录，只复制测试所需的本体文件。
Copy-Item -LiteralPath (Join-Path $RetailWin64 $ship) -Destination (Join-Path $target $ship)
$gameHash = Digest (Join-Path $target $ship)
Check ($gameHash -eq '181c49ffb522b3eb01014c84fd9d3a2a5c0b66ae80a6a6addff4bdd6f8125843') 'Unsupported game build'
$dll = Join-Path $target 'Payload.dll'
$part = Join-Path $player 'components/offline/base.zip'
$hold = Join-Path $run 'base.zip'
Copy-Item -LiteralPath $part -Destination $hold
Remove-Item -LiteralPath $part
Install 'missing-dependency' $false '缺少离线组件 base.zip'
Check (@(Get-ChildItem -LiteralPath $target -Force).Count -eq 1) 'Missing offline component changed game directory'
[IO.File]::WriteAllText($part, 'QA corrupt offline component')
Install 'corrupt-dependency' $false '离线组件 base.zip 校验失败'
Check (@(Get-ChildItem -LiteralPath $target -Force).Count -eq 1) 'Corrupt offline component changed game directory'
Copy-Item -LiteralPath $hold -Destination $part -Force
Install 'fresh' $true 'live69 已就绪'
Check (!(Test-Path -LiteralPath (Join-Path $player 'orbital_profile/downloads/community'))) 'Offline install created a download cache'
Check ((Digest $dll) -eq $expected) 'Fresh install used the wrong component'
$server = Join-Path $target 'BoundaryMetaServer-main'
$node = Join-Path $target 'nodejs/node.exe'
Push-Location $server
try { & $node -e "for (const name of ['express','body-parser','protobufjs']) require(name); console.log(process.version)"; Check ($LASTEXITCODE -eq 0) 'Archive server dependencies unavailable' } finally { Pop-Location }
$config = Join-Path $target 'ServerLauncher/serverconfig.json'
$dataDir = Join-Path $server 'data/loadouts'
Check (!(Test-Path -LiteralPath $dataDir)) 'Package imported player data'
[void][IO.Directory]::CreateDirectory($dataDir)
$profile = Join-Path $dataDir 'qa-install.json'
[IO.File]::WriteAllText($profile, '{"qa":"keep"}')
$settings = Get-Content -LiteralPath $config -Raw | ConvertFrom-Json
$settings.serverName = 'QA preserve this room'
[IO.File]::WriteAllText($config, ($settings | ConvertTo-Json))
$profileHash = Digest $profile
$configHash = Digest $config
Install 'repeat' $true '保持不变'
Check (!(Test-Path -LiteralPath (Join-Path $target '.brt-payload-backups'))) 'Repeat created a spurious backup'
# 离线归档中的原版 DLL 与固定上游相同，用它模拟旧版玩家。
$upstream = [IO.Compression.ZipFile]::OpenRead((Join-Path $player 'components/offline/server.zip'))
try { [IO.Compression.ZipFileExtensions]::ExtractToFile($upstream.GetEntry('Payload.dll'), $dll, $true) } finally { $upstream.Dispose() }
$old = Digest $dll
Check ($old -eq 'acaaaf17837ac418cf1350c586ca7c06c8d62f04348e0a9dc3e4d6c77d43e455') 'Unexpected upstream component'
Install 'upgrade' $true '已备份旧组件'
$backups = @(Get-ChildItem -LiteralPath (Join-Path $target '.brt-payload-backups') -Filter Payload.dll -Recurse -File)
Check (($backups.Count -eq 1) -and ((Digest $backups[0].FullName) -eq $old) -and ((Digest $dll) -eq $expected)) 'Upgrade or backup verification failed'
Install 'after-upgrade' $true '保持不变'
$oldHashes = @{
    live69=@($expected); live68=@('9965ed2cf183d7a5c18928d92d20c76ed75cacacae352f3ca76160475b292b29'); live67=@('89a542afa5a37399a44da96fe3a8b3313aec6e1c8bd2bffcf1f98b124c9cc7c3'); live66=@('b03484a5ed1aeea9dea2e2899ebb84e2550f33da955766d944b6a4ba8219dd29'); live65=@('1b2ec727fe989e8410678ef09f0585504a5964ef0bac30799b2540d3d9976e89'); live64=@('80ce884079af7bf6f1b07d817c2b305ed0cc399ecd4a017de6a6568559960994'); live63=@('3aaabf448c401416333e9f670cfea6687ee2ec33dc09325cc8e0129f80a2879e'); live62=@('55b331ad9ef6bbea882cb99ac72eb6c1a35b497e000f950c5201d69f99267cfd'); live61=@('e326fb4b7914d18930c1e49235106189b40fedb2e46f112680bc45ac05df18f8'); live60=@('d0c3bc37db7e7ff45244e5357a2e2108d353eee991603e45c0a6aa7f9ef3ca5f'); live59=@('943bee937c6407a889c4c29c473ff8ad4a457262fafce79077013a8a42146b84'); live58=@('b890139bb0100dc74899613bdfc94c8e82c91e0f588bee3287b9e114095aa079'); live57=@('3e1c873d07110b464cd7fc6a720e449f93d7b57e1e8915970d4d6072babe6198'); live56=@('e64f587a19d20935de87619cea96fee3266b1cce5f398b48eda32890ae6ab03c'); live55=@('b1c2e4442adcb3c96f6ac321a722b33cf07fff8b890ee88760083c843ece2fe6'); live54=@('dacc2b0b8927096f3110370c185bffcd6236d81672459d6682414e0727f51669'); live53=@('bdb3cfcd7e9fb7c82ef89ca3ebbe6993cc5f3a763db9032587570656833dc29b'); live52=@('2cb2456cfba8a936212ac89e52e4c5c426bba295128e85f187a4b98e0b03b047'); live51=@('34ad2c934de604acb265a1ec2b513071dada7ba91d5859196dc1d4ce4dce97a5'); live50=@('7d1edf74c0868efa42a32505220c2169fd2081b17abaa9152acd4348adc19fe6'); live49=@('93f7caf065c04f98b2646e0633e16ff3243938eb692b4b52cd6cbbdc0723512c'); live48=@('97eb975377657151406c74ff9a7110ac613ad60402dac6ce76229e734bea7f4e'); live47=@('e4f480c54a6f792e1b40eb7e61b642c89e7e755d6b78c448b9a2ec042465c63c','882b0d50e80de5adcd6009153c7924d044bae9359aa0129b1d9cc5cf7ffd7967','97fee916b272158a83f7888b0bbd77550c337730d3be378f30d6e82b1d76c7d6','f5fb23005bdcb8a030fb01908e79e28d3cc76b83da55a4767467b8c9354d8720','64c18bfbc8f4b4649913d5798923bc064d1cf8dd2070dc3b4683ae40b377e4e6','4f70488812902f278091ee29ba7c1032cf1263dae1d4535eba2ddca69d762213')
    live46='99358bf3bf67d46095406ab72e0007b27d55529e6962f9b8eca37aa77d02222f'
    live45='aac377cf254d20793b165ba66213cc06caaf0dae300e22688b0c265fce9a3506'
    'live44-radar'='40780fd95da980868e15ba8f6af898206ea67f6d66561c3f29a7097ef7673104'
    live43='dbacaf4a67fd953c90864df4b0205edb4c58b52784a9b028bc930a54017f6711'
    live42='d679ad4f972b8a974a3dafb2e23d72076b14bbfa25448e203f1f0e92a3899c05'
    live41='b6195bf1a68e6ffe005888baf22dd12f91c4c8938e69de48702160dcad4b2bc0'
    live39='6982f63b4542429157b3a48f99bf2daa38cf7616d3dc47e1381817f221c1a30e'
    live40='0c18c5bfc9d923be2bf6162e68ddc70f014eb0a79e4eec7a37f91bef9b860941'
}
foreach ($previousPath in $PreviousPlayerArchive) {
    $previous = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $previousPath).Path)
    try {
        $entries = @($previous.Entries | Where-Object FullName -match '^components/gameplay/live\d+(?:-radar)?/Payload\.dll$')
        Check ($entries.Count -eq 1) 'Expected a single supported previous player component'
        $label = $entries[0].FullName.Split('/')[2]
        Check ($oldHashes.ContainsKey($label)) 'Unsupported previous player component'
        [IO.Compression.ZipFileExtensions]::ExtractToFile($entries[0], $dll, $true)
    } finally { $previous.Dispose() }
    $from = Digest $dll
    if ($label -eq 'live69' -and $from -eq $expected) {
        # 重新安装同一玩法组件不应替换 DLL 或生成备份。
        $beforeTime = (Get-Item -LiteralPath $dll).LastWriteTimeUtc
        Install "retain-player-$label-$($from.Substring(0,8))" $true '保持不变'
        $after = @(Get-ChildItem -LiteralPath (Join-Path $target '.brt-payload-backups') -Filter Payload.dll -Recurse -File)
        Check (($after.Count -eq $backups.Count) -and ((Digest $dll) -eq $from) -and ((Get-Item -LiteralPath $dll).LastWriteTimeUtc -eq $beforeTime)) 'Unchanged player module was backed up or replaced'
        continue
    }
    Check ($from -in @($oldHashes[$label])) 'Previous player module digest mismatch'
    $beforeCount = $backups.Count
    Install "upgrade-from-player-$label-$($from.Substring(0,8))" $true '已备份旧组件'
    $backups = @(Get-ChildItem -LiteralPath (Join-Path $target '.brt-payload-backups') -Filter Payload.dll -Recurse -File)
    Check (($backups.Count -eq ($beforeCount + 1)) -and (@($backups | Where-Object { (Digest $_.FullName) -eq $from }).Count -eq 1) -and ((Digest $dll) -eq $expected)) 'Previous player build was not backed up and upgraded'
}
[IO.File]::WriteAllText($dll, 'qa unknown component')
$unknown = Digest $dll
Install 'unknown' $false '已保留原文件'
Check ((Digest $dll) -eq $unknown) 'An unknown component was overwritten'
Install 'stale-confirmation' $false '已发生变化' $old
Check ((Digest $dll) -eq $unknown) 'Stale confirmation overwrote Payload.dll'
$dxgi = Join-Path $target 'dxgi.dll'
$expectedDxgi = [IO.File]::ReadAllBytes($dxgi)
[IO.File]::WriteAllText($dxgi, 'QA incompatible loader in a complete installation')
$conflictHash = Digest $dxgi
Install 'complete-with-conflicting-loader' $false '已保留原件：dxgi.dll' $unknown
Check (((Digest $dxgi) -eq $conflictHash) -and ((Digest $dll) -eq $unknown)) 'Switch ignored the loader conflict'
[IO.File]::WriteAllBytes($dxgi, $expectedDxgi)
$beforeCount = $backups.Count
Install 'switch-complete' $true '旧 Payload.dll 备份' $unknown
$backups = @(Get-ChildItem -LiteralPath (Join-Path $target '.brt-payload-backups') -Filter Payload.dll -Recurse -File)
$original = @($backups | Where-Object { (Digest $_.FullName) -eq $unknown })
Check (($original.Count -eq 1) -and ($backups.Count -eq ($beforeCount + 1)) -and ((Digest $dll) -eq $expected)) 'New or original payload did not pass verification'
Install 'repeat-after-switch' $true '保持不变'
Check (@(Get-ChildItem -LiteralPath (Join-Path $target '.brt-payload-backups') -Filter Payload.dll -Recurse -File).Count -eq $backups.Count) 'Repeat made a new backup'

# 在独立副本验证指南中的回退，不碰候选成品、安装夹具或 Steam。
$restored = Join-Path $run 'restore-copy/Win64'
[void][IO.Directory]::CreateDirectory($restored)
$restoreDll = Join-Path $restored 'Payload.dll'
$savedBrt = Join-Path $run 'restore-copy/BRT-Payload.saved'
Copy-Item -LiteralPath $dll -Destination $restoreDll
Move-Item -LiteralPath $restoreDll -Destination $savedBrt
Copy-Item -LiteralPath $original[0].FullName -Destination $restoreDll
Check (((Digest $restoreDll) -eq $unknown) -and ((Digest $savedBrt) -eq $expected) -and ((Digest $dll) -eq $expected)) 'Restore verification failed'
Write-Output "restore-copy : SHA-256 $(Digest $restoreDll); previous live69 $(Digest $savedBrt)"
Check (((Digest $profile) -eq $profileHash) -and ((Digest $config) -eq $configHash) -and ((Digest (Join-Path $target $ship)) -eq $gameHash)) 'User data, room config, or game binary changed'
$target = Join-Path $run 'unsupported/ProjectBoundary/Binaries/Win64'
[void][IO.Directory]::CreateDirectory($target)
[IO.File]::WriteAllText((Join-Path $target $ship), 'qa unsupported game build')
Install 'unsupported-game' $false 'Steam Build 14530908'
Check (@(Get-ChildItem -LiteralPath $target -Force).Count -eq 1) 'Unsupported game directory was changed'
$target = Join-Path $run 'QA 旧标记 (D 盘)/ProjectBoundary/Binaries/Win64'
[void][IO.Directory]::CreateDirectory($target)
Copy-Item -LiteralPath (Join-Path $RetailWin64 $ship) -Destination (Join-Path $target $ship)
$marker = Join-Path $target 'project_rebound_version.txt'
[IO.File]::WriteAllText($marker, 'v0.8.4' + [Environment]::NewLine)
$markerHash = Digest $marker
Check (!(Test-Path (Join-Path $target 'nodejs/node.exe')) -and !(Test-Path (Join-Path $target 'BoundaryMetaServer-main'))) 'Expected the reported missing components'
Install 'recover-stale-marker' $true 'live69 已就绪'
Check ((Digest $marker) -eq $markerHash) 'Original marker was changed'
Check ((Digest (Join-Path $target $ship)) -eq $gameHash) 'Retail game was changed during repair'
Check ((Digest (Join-Path $target 'Payload.dll')) -eq $expected) 'Repair installed the wrong gameplay component'
$server = Join-Path $target 'BoundaryMetaServer-main'
$node = Join-Path $target 'nodejs/node.exe'
Push-Location $server
try {
    & $node -e "for (const name of ['express','body-parser','protobufjs']) require(name); console.log(process.version)"
    Check ($LASTEXITCODE -eq 0) 'Repaired server dependencies are not usable'
} finally { Pop-Location }
Install 'repeat-after-repair' $true '保持不变'
$target = Join-Path $run 'QA 第三方社区组件/ProjectBoundary/Binaries/Win64'
[void][IO.Directory]::CreateDirectory($target)
Copy-Item -LiteralPath (Join-Path $RetailWin64 $ship) -Destination (Join-Path $target $ship)
$dll = Join-Path $target 'Payload.dll'
[IO.File]::WriteAllText($dll, 'qa unknown component')
$badBackup = Join-Path $target '.brt-payload-backups'
[IO.File]::WriteAllText($badBackup, 'QA backup path is already a regular file')
$badBackupHash = Digest $badBackup
Install 'cannot-back-up' $false '备份目录无效' $unknown
Check (((Digest $dll) -eq $unknown) -and ((Digest $badBackup) -eq $badBackupHash) -and (@(Get-ChildItem -LiteralPath $target -Force).Count -eq 3)) 'A failed backup changed the partial game directory'
Remove-Item -LiteralPath $badBackup
Install 'switch-partial' $true '旧 Payload.dll 备份' $unknown
$original = @(Get-ChildItem -LiteralPath (Join-Path $target '.brt-payload-backups') -Filter Payload.dll -Recurse -File)
Check (($original.Count -eq 1) -and ((Digest $original[0].FullName) -eq $unknown) -and ((Digest $dll) -eq $expected)) 'Partial switch installed or retained the wrong bytes'
Check (Test-Path -LiteralPath (Join-Path $target 'nodejs/node.exe') -PathType Leaf) 'Partial switch did not install Node'
$target = Join-Path $run 'QA 非标社区 DLL/ProjectBoundary/Binaries/Win64'
[void][IO.Directory]::CreateDirectory($target)
Copy-Item -LiteralPath (Join-Path $RetailWin64 $ship) -Destination (Join-Path $target $ship)
$custom = Join-Path $target 'dxgi.dll'
[IO.File]::WriteAllText($custom, 'do not overwrite')
$customHash = Digest $custom
Install 'partial-with-custom-dll' $false '已保留原件：dxgi.dll'
Check (((Digest $custom) -eq $customHash) -and (@(Get-ChildItem -LiteralPath $target -Force).Count -eq 2)) 'A real conflict must leave the directory intact'
Write-Output "PASS: $run"
