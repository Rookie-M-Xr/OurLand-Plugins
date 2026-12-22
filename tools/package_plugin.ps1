<#
.SYNOPSIS
    一键校验并将 OurLand 插件目录打包为可导入的 .zip 安装包。
.EXAMPLE
    powershell -File tools/package_plugin.ps1 -PluginDir build/dist -OutZip my-plugin.zip
#>
param(
    [Parameter(Mandatory = $true)][string]$PluginDir,
    [Parameter(Mandatory = $true)][string]$OutZip
)

$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$checkScript = Join-Path $scriptDir "check_plugin.ps1"

Write-Output "[1/3] 校验插件清单与 ABI 兼容性..."
& $checkScript -PluginDir $PluginDir
if ($LASTEXITCODE -ne 0) {
    throw "插件校验未通过，已中止打包。"
}

Write-Output "[2/3] 生成压缩包 $OutZip ..."
$resolvedSrc = (Resolve-Path $PluginDir).Path
if (Test-Path $OutZip) { Remove-Item -Force $OutZip }
$outParent = Split-Path -Parent (Resolve-Path -LiteralPath (Split-Path -Parent $OutZip) -ErrorAction SilentlyContinue)
if (-not [string]::IsNullOrEmpty($outParent) -and -not (Test-Path $outParent)) {
    New-Item -ItemType Directory -Path $outParent -Force | Out-Null
}
Compress-Archive -Path (Join-Path $resolvedSrc "*") -DestinationPath $OutZip -CompressionLevel Optimal

Write-Output "[3/3] 复检生成的 ZIP 安全约束..."
& $checkScript -ZipPath $OutZip
if ($LASTEXITCODE -ne 0) {
    throw "ZIP 安全复检失败。"
}

Write-Output "打包完成：$OutZip"
