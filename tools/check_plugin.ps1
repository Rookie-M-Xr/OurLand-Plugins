<#
.SYNOPSIS
    OurLand 插件元数据、ABI 兼容性与打包安全本地校验脚本（无需 Python）。
.EXAMPLE
    powershell -File tools/check_plugin.ps1 -PluginDir examples/01-minimal-plugin
    powershell -File tools/check_plugin.ps1 -ScanDirs examples,official
#>
param(
    [string]$PluginDir = "",
    [string]$ZipPath = "",
    [string[]]$ScanDirs = @(),
    [string]$HostAbi = "1.0.0",
    [string]$HostD3Abi = "4.1",
    [string]$HostVersion = "1.2.2"
)

$ErrorActionPreference = "Stop"

function Parse-SemVer([string]$v) {
    if ($v.Trim() -match '^(\d+)\.(\d+)\.(\d+)') {
        return @([int]$Matches[1], [int]$Matches[2], [int]$Matches[3])
    }
    throw "非法 SemVer 版本号: $v"
}

function Compare-SemVer($a, $b) {
    for ($i = 0; $i -lt 3; $i++) {
        if ($a[$i] -lt $b[$i]) { return -1 }
        if ($a[$i] -gt $b[$i]) { return 1 }
    }
    return 0
}

function Test-SafeRelPath([string]$rel) {
    $s = $rel.Trim()
    if ([string]::IsNullOrEmpty($s) -or $s.Length -gt 260) { return $false }
    if ($s.StartsWith("/") -or $s.StartsWith("\") -or $s.Contains(":")) { return $false }
    $parts = ($s -replace '\\', '/').Split('/', [System.StringSplitOptions]::RemoveEmptyEntries)
    if ($parts.Count -eq 0) { return $false }
    foreach ($p in $parts) {
        if ($p -eq "." -or $p -eq "..") { return $false }
    }
    return $true
}

function Parse-D3Abi($v) {
    if ($v -is [int] -or $v -is [long] -or $v -is [double]) {
        $n = [int]$v
        if ($n -lt 0 -or [double]$n -ne [double]$v) { throw "非法 d3.abiVersion: $v" }
        if ($n -ge 1000) { return @([int][math]::Floor($n / 1000), ($n % 1000)) }
        return @($n, 0)
    }
    $s = ([string]$v).Trim()
    if ($s -match '^[vV]?(\d+)(?:\.(\d+))?$') {
        if ([string]::IsNullOrEmpty($Matches[2])) {
            $n = [int]$Matches[1]
            if ($n -ge 1000) { return @([int][math]::Floor($n / 1000), ($n % 1000)) }
            return @($n, 0)
        }
        $min = [int]$Matches[2]
        if ($min -ge 1000) { throw "非法 d3.abiVersion 次版本: $v" }
        return @([int]$Matches[1], $min)
    }
    throw "非法 d3.abiVersion: $v"
}

$hostAbiVec = Parse-SemVer $HostAbi
$hostD3AbiVec = Parse-D3Abi $HostD3Abi
$hostVerVec = Parse-SemVer $HostVersion

function Test-OnePluginDir([string]$dirPath) {
    $errs = New-Object System.Collections.Generic.List[string]
    $warns = New-Object System.Collections.Generic.List[string]
    $mfPath = Join-Path $dirPath "plugin.json"

    if (-not (Test-Path $mfPath)) {
        $errs.Add("缺少 plugin.json: $mfPath")
        return @{ Errors = $errs; Warnings = $warns }
    }
    if ((Get-Item $mfPath).Length -gt 65536) {
        $errs.Add("plugin.json 超过 64 KiB 上限")
        return @{ Errors = $errs; Warnings = $warns }
    }

    try {
        $obj = Get-Content -Raw -Encoding UTF8 $mfPath | ConvertFrom-Json
    } catch {
        $errs.Add("plugin.json JSON 解析失败: $_")
        return @{ Errors = $errs; Warnings = $warns }
    }

    $id = [string]$obj.id
    if ($id -notmatch '^[a-z0-9][a-z0-9._-]{1,63}$' -or $id.Contains("..")) {
        $errs.Add("id 非法: '$id'")
    }
    if ([string]::IsNullOrWhiteSpace([string]$obj.name)) {
        $errs.Add("name 不能为空")
    }
    # name: at most 16 Unicode code points (host shows it on one line and rejects longer names).
    $nameText = ([string]$obj.name).Trim()
    if (-not [string]::IsNullOrWhiteSpace($nameText)) {
        $nameChars = 0
        for ($i = 0; $i -lt $nameText.Length; $i++) {
            if (-not [char]::IsLowSurrogate($nameText[$i])) { $nameChars++ }
        }
        if ($nameChars -gt 16) {
            $errs.Add("name 超过 16 个字符（当前 $nameChars 个）: '$nameText'")
        }
    }

    # releaseDate: optional, strict yyyy-MM-dd. Host silently ignores invalid values,
    # so report them here to help authors notice.
    $rdProp = $obj.PSObject.Properties['releaseDate']
    if ($null -ne $rdProp -and $null -ne $rdProp.Value) {
        if ($rdProp.Value -isnot [string]) {
            $errs.Add("releaseDate 必须是字符串（yyyy-MM-dd）")
        } else {
            $rd = $rdProp.Value.Trim()
            if ($rd.Length -gt 0) {
                $parsed = [datetime]::MinValue
                $ok = ($rd -cmatch '^\d{4}-\d{2}-\d{2}$') -and [datetime]::TryParseExact(
                    $rd, 'yyyy-MM-dd', [Globalization.CultureInfo]::InvariantCulture,
                    [Globalization.DateTimeStyles]::None, [ref]$parsed)
                if (-not $ok) {
                    $errs.Add("releaseDate 格式非法（须为严格的 yyyy-MM-dd，如 2026-12-22）: '$rd'")
                }
            }
        }
    }

    $apiVer = if ($null -ne $obj.apiVersion) { [int]$obj.apiVersion } else { 1 }
    if ($apiVer -ne $hostAbiVec[0]) {
        $errs.Add("ABI 主版本不兼容：apiVersion=$apiVer，宿主支持 $($hostAbiVec[0])")
    }

    if ($null -ne $obj.abiVersion -and -not [string]::IsNullOrWhiteSpace([string]$obj.abiVersion)) {
        try {
            $pAbi = Parse-SemVer ([string]$obj.abiVersion)
            if ($pAbi[0] -ne $hostAbiVec[0]) {
                $errs.Add("abiVersion 主版本不兼容：$($obj.abiVersion)")
            } elseif ($pAbi[1] -gt $hostAbiVec[1]) {
                $errs.Add("abiVersion 次版本($($pAbi[1])) 高于宿主($($hostAbiVec[1]))")
            }
        } catch {
            $errs.Add("abiVersion 格式非法: $($obj.abiVersion)")
        }
    }

    if ($null -ne $obj.minHostVersion -and -not [string]::IsNullOrWhiteSpace([string]$obj.minHostVersion)) {
        try {
            $reqHost = Parse-SemVer ([string]$obj.minHostVersion)
            if ((Compare-SemVer $hostVerVec $reqHost) -lt 0) {
                $errs.Add("需要 OurLand >= $($obj.minHostVersion)（当前模拟 $HostVersion）")
            }
        } catch {
            $errs.Add("minHostVersion 格式非法: $($obj.minHostVersion)")
        }
    }

    $rt = ([string]$obj.runtime).Trim().ToLowerInvariant()
    if ($rt -notin @("d1", "declarative", "d2", "process", "d3", "native")) {
        $errs.Add("未知 runtime（仅支持 d1 / d2 / d3）: '$rt'")
    }

    $detail = ([string]$obj.detailKind).Trim().ToLowerInvariant()
    if (-not [string]::IsNullOrEmpty($detail) -and $detail -notin @("service", "card", "window", "fullcard", "full_card", "page")) {
        $errs.Add("未知 detailKind: '$detail'")
    }

    if ($rt -in @("d1", "declarative")) {
        $nb = ([string]$obj.nativeBridge).Trim()
        if ([string]::IsNullOrEmpty($nb)) {
            $url = ([string]$obj.d1.url).Trim()
            if (-not $url.ToLowerInvariant().StartsWith("https://")) {
                $errs.Add("D1 插件 url 必须以 https:// 开头: '$url'")
            }
            if ($null -eq $obj.d1.allowedDomains -or $obj.d1.allowedDomains.Count -eq 0) {
                $errs.Add("D1 插件必须声明非空 d1.allowedDomains")
            }
        }
    } elseif ($rt -in @("d2", "process")) {
        $exe = ([string]$obj.d2.executable).Trim()
        if (-not (Test-SafeRelPath $exe)) {
            $errs.Add("d2.executable 路径非法: '$exe'")
        } elseif (-not (Test-Path (Join-Path $dirPath $exe))) {
            $warns.Add("尚未编译生成 $exe（打包分发前请先编译）")
        }
    } elseif ($rt -in @("d3", "native")) {
        $entry = ([string]$obj.d3.entry).Trim()
        if (-not (Test-SafeRelPath $entry)) {
            $errs.Add("d3.entry 路径非法: '$entry'")
        } elseif (-not (Test-Path (Join-Path $dirPath $entry))) {
            $warns.Add("尚未编译生成 $entry（打包分发前请先编译）")
        }
        if ($null -ne $obj.d3.abiVersion -and -not [string]::IsNullOrWhiteSpace([string]$obj.d3.abiVersion)) {
            try {
                $d3Abi = Parse-D3Abi $obj.d3.abiVersion
                if ($d3Abi[0] -ne $hostD3AbiVec[0]) {
                    $errs.Add("d3.abiVersion 主版本不兼容：插件为 v$($d3Abi[0]).$($d3Abi[1])，宿主支持 v$($hostD3AbiVec[0]).$($hostD3AbiVec[1])")
                } elseif ($d3Abi[1] -gt $hostD3AbiVec[1]) {
                    $errs.Add("d3.abiVersion 次版本高于宿主：插件需要 v$($d3Abi[0]).$($d3Abi[1])，宿主仅支持 v$($hostD3AbiVec[0]).$($hostD3AbiVec[1])")
                }
            } catch {
                $errs.Add("$_")
            }
        }
    }

    return @{ Errors = $errs; Warnings = $warns }
}

$targets = New-Object System.Collections.Generic.List[string]
if (-not [string]::IsNullOrEmpty($PluginDir)) { $targets.Add($PluginDir) }
foreach ($rawSd in $ScanDirs) {
    foreach ($sd in ($rawSd -split ',')) {
        $sdTrim = $sd.Trim()
        if ([string]::IsNullOrEmpty($sdTrim)) { continue }
        Get-ChildItem -Path $sdTrim -Filter "plugin.json" -Recurse | ForEach-Object {
            $targets.Add($_.DirectoryName)
        }
    }
}

$totalErrs = 0
foreach ($t in $targets) {
    $res = Test-OnePluginDir $t
    $tag = if ($res.Errors.Count -eq 0) { "PASS" } else { "FAIL" }
    Write-Output "[$tag] $t"
    foreach ($w in $res.Warnings) { Write-Output "  [WARN] $w" }
    foreach ($e in $res.Errors)   { Write-Output "  [ERR]  $e" }
    $totalErrs += $res.Errors.Count
}

if (-not [string]::IsNullOrEmpty($ZipPath)) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $fi = Get-Item $ZipPath
    $zipErrs = New-Object System.Collections.Generic.List[string]
    if ($fi.Length -gt 33554432) { $zipErrs.Add("ZIP 体积超过 32 MiB 上限") }
    $archive = [System.IO.Compression.ZipFile]::OpenRead($fi.FullName)
    try {
        if ($archive.Entries.Count -eq 0) { $zipErrs.Add("ZIP 为空") }
        if ($archive.Entries.Count -gt 500) { $zipErrs.Add("ZIP 文件数超过 500 上限") }
        [long]$totalUncomp = 0
        $hasManifest = $false
        foreach ($entry in $archive.Entries) {
            if (-not $entry.FullName.EndsWith("/") -and -not (Test-SafeRelPath $entry.FullName)) {
                $zipErrs.Add("安全拦截：ZIP 含非法路径 $($entry.FullName)")
            }
            $totalUncomp += $entry.Length
            if ($entry.FullName -match '^([^/]+/)?plugin\.json$') { $hasManifest = $true }
        }
        if ($totalUncomp -gt 67108864) { $zipErrs.Add("ZIP 解压总体积超过 64 MiB 上限") }
        if (-not $hasManifest) { $zipErrs.Add("ZIP 内未找到 plugin.json") }
    } finally {
        $archive.Dispose()
    }
    $tag = if ($zipErrs.Count -eq 0) { "PASS" } else { "FAIL" }
    Write-Output "[$tag] $ZipPath"
    foreach ($e in $zipErrs) { Write-Output "  [ERR]  $e" }
    $totalErrs += $zipErrs.Count
}

Write-Output "Total errors: $totalErrs"
if ($totalErrs -gt 0) { exit 1 }
