# Builds, signs and checks the Windows installer.
# WRITTEN, NEVER RUN: no Windows machine or certificate was available. See ..\README.md.
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $BuildDir,
    [Parameter(Mandatory)] [ValidatePattern('^\d+\.\d+\.\d+$')] [string] $Version,
    [string] $CertificateThumbprint,
    [string] $TimestampUrl,
    [string] $OutputDir = 'dist',
    [switch] $Development
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$identity = Get-Content (Join-Path $root 'cmake\Identity.cmake') -Raw
function Read-Identity([string] $key) {
    $match = [regex]::Match($identity, '(?m)^\s*set\s*\(\s*' + $key + '\s+"([^"]*)"')
    if (-not $match.Success) { throw "$key is not set in cmake\Identity.cmake" }
    $match.Groups[1].Value
}
$product = Read-Identity 'SYNTH_PRODUCT_NAME'
$company = Read-Identity 'SYNTH_COMPANY_NAME'

$placeholder = ($company -eq 'DevVendor') -or ((Read-Identity 'SYNTH_MANUFACTURER_CODE') -eq 'Devv') -or
               ((Read-Identity 'SYNTH_PLUGIN_CODE') -eq 'Sy01') -or ($product -match 'moog')
if ($placeholder -and -not $Development) {
    throw 'The name, company or codes are not settled (D101, D120). Use -Development only to test this script.'
}
$sign = -not $Development
if ($sign -and (-not $CertificateThumbprint -or -not $TimestampUrl)) {
    throw 'A release needs -CertificateThumbprint and -TimestampUrl.'
}

$artefacts = Join-Path (Resolve-Path $BuildDir).Path 'plugin\SynthPlugin_artefacts\Release'
$vst3 = Join-Path $artefacts "VST3\$product.vst3"
$app = Join-Path $artefacts "Standalone\$product.exe"
$binary = Join-Path $vst3 "Contents\x86_64-win\$product.vst3"
foreach ($path in @($vst3, $app, $binary)) {
    if (-not (Test-Path $path)) { throw "Not built: $path" }
}

function Invoke-Checked([string] $tool, [string[]] $arguments) {
    & $tool @arguments
    if ($LASTEXITCODE -ne 0) { throw "$tool failed with exit code $LASTEXITCODE" }
}
function Protect-File([string] $path) {
    Invoke-Checked 'signtool.exe' @('sign', '/fd', 'SHA256', '/td', 'SHA256', '/tr', $TimestampUrl,
                                    '/sha1', $CertificateThumbprint, $path)
    Invoke-Checked 'signtool.exe' @('verify', '/pa', '/v', $path)
}

if ($sign) { Protect-File $binary; Protect-File $app }

New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
$name = "$product-$Version-windows-x64"
if ($Development) { $name += '-DEVELOPMENT-UNSIGNED' }
Invoke-Checked 'ISCC.exe' @("/DProduct=$product", "/DCompany=$company", "/DVersion=$Version",
    "/DVst3=$vst3", "/DApp=$app", "/DOutputName=$name", "/DOutputDir=$((Resolve-Path $OutputDir).Path)",
    (Join-Path $PSScriptRoot 'installer.iss'))

$installer = Join-Path (Resolve-Path $OutputDir).Path "$name.exe"
if (-not (Test-Path $installer)) { throw "The installer was not made: $installer" }
if ($sign) { Protect-File $installer }
Get-FileHash $installer -Algorithm SHA256 | Format-List
Write-Host "Made $installer. Now test it on a clean machine."
