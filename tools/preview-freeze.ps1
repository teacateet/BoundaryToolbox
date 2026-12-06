# 已撤回的玩家版本不能因维护编译仍沿用同一个版本号而再次产包。
function Assert-PreviewVersionAvailable {
    param([string]$AuditRoot, [string]$Version, [string]$Executable)
    $record = Join-Path $AuditRoot "release-audit-$Version/receipt.json"
    if (!(Test-Path -LiteralPath $record -PathType Leaf)) { return }
    $audit = Get-Content -LiteralPath $record -Raw -Encoding utf8 | ConvertFrom-Json -ErrorAction Stop
    if ([string]$audit.version -cne $Version) { throw "Invalid freeze receipt for BRT $Version" }
    if ($audit.playerHandoff -eq 'withheld') {
        throw "BRT $Version 已撤下玩家验收；保留冻结包，局内验证完成后请使用新的版本号。"
    }
    if ($audit.exeSha256 -and $audit.exeSha256 -ine (Get-FileHash -Algorithm SHA256 -LiteralPath $Executable).Hash) {
        throw "BRT $Version 已冻结为另一份 EXE，不能用同一版本号覆盖。"
    }
}

# README 的下载按钮、版本说明和随包指南必须和待打包 EXE 同版，避免玩家点进旧包。
function Assert-PreviewDownloadLinks {
    param([string]$Version, [string]$Readme, [string]$Guide)
    $releases = 'https://github.com/teacateet/BoundaryToolbox/releases'
    $download = "$releases/download/v$Version/BRT-$Version-preview-win64.zip"
    if ($Version -in '19.20.46','19.20.47','19.20.48','19.20.49','19.20.50','19.20.51','19.20.52','19.20.53','19.20.54','19.20.55','19.20.56','19.20.57','19.20.58','19.20.59','19.20.60','19.20.61','19.20.62','19.20.63','19.20.64','19.20.65','19.20.66','19.20.67','19.20.70') {
        $label = if ($Version -eq '19.20.70') { 'live69' } elseif ($Version -eq '19.20.67') { 'live68' } elseif ($Version -in '19.20.64','19.20.65','19.20.66') { 'live67' } elseif ($Version -eq '19.20.63') { 'live66' } elseif ($Version -eq '19.20.62') { 'live65' } elseif ($Version -eq '19.20.61') { 'live64' } elseif ($Version -eq '19.20.60') { 'live63' } elseif ($Version -eq '19.20.59') { 'live62' } elseif ($Version -eq '19.20.58') { 'live61' } elseif ($Version -eq '19.20.57') { 'live60' } elseif ($Version -eq '19.20.56') { 'live59' } elseif ($Version -eq '19.20.55') { 'live58' } elseif ($Version -eq '19.20.54') { 'live57' } elseif ($Version -eq '19.20.53') { 'live56' } elseif ($Version -eq '19.20.52') { 'live55' } elseif ($Version -eq '19.20.51') { 'live54' } elseif ($Version -eq '19.20.50') { 'live53' } elseif ($Version -eq '19.20.49') { 'live52' } elseif ($Version -eq '19.20.48') { 'live51' } elseif ($Version -eq '19.20.47') { 'live50' } else { 'live49' }
        # 本地验收包只链接真实存在的公开发布页和本地更新日志。
        if (!$Readme.Contains("[下载已公开的 Windows x64 玩家工具箱]($releases)") -or
            !$Readme.Contains("[$Version 本地更新日志](docs/BRT-$Version.md)") -or
            !$Guide.Contains("**Windows x64 · BRT $Version · $label。**") -or
            !$Guide.Contains("[项目发布页]($releases)") -or
            $Readme.Contains($download) -or $Guide.Contains($download)) {
            throw "BRT $Version 本地包说明缺失，或链接到未发布的玩家包。"
        }
        return
    }
    $buttons = [regex]::Matches($Readme, '(?m)^\*\*\[下载 Windows x64 玩家工具箱[^\r\n]+')
    $expectedButton = "**[下载 Windows x64 玩家工具箱（ZIP，$Version 预览版）]($download)**"
    if ($buttons.Count -ne 1 -or !$buttons[0].Value.StartsWith($expectedButton, [StringComparison]::Ordinal) -or
        !$buttons[0].Value.Contains("[版本说明与校验值]($releases/tag/v$Version)")) {
        throw "README 的玩家下载按钮或版本说明未更新为 BRT $Version。"
    }
    if (!$Guide.Contains("**Windows x64 · BRT $Version ·") -or
        !$Guide.Contains("[下载 Windows x64 玩家包]($download)")) {
        throw "玩家指南的版本或下载地址未更新为 BRT $Version。"
    }
}
