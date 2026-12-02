# Exercise startup recovery against a supplied SDK without rebuilding the DLL.
param(
    [Parameter(Mandatory)][string]$SdkDir,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateRange(1, 32)][int]$LiveRuns = 8
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $SdkDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$sdkFiles = @("$sdk/xge.dll", "$sdk/xge.lib")
$sdkHashes = Get-FileHash -LiteralPath $sdkFiles
New-Item -ItemType Directory -Path $out, "$out/tmp" -Force | Out-Null
Copy-Item -LiteralPath $sdkFiles[0] -Destination "$out/xge.dll"
if ((Get-FileHash -LiteralPath "$out/xge.dll").Hash -ne $sdkHashes[0].Hash) {
    throw 'Copied DLL differs from the SDK input'
}
$exe = "$out/xui_toolbar_win32_accessibility_test.exe"
$startup = 'Toolbar UIA: ElementFromHandle startup attempt'

function Invoke-Probe([string]$Label, [string[]]$ProbeArgs = @()) {
    $log = "$out/$Label.log"
    & $exe @ProbeArgs *> $log
    $code = $LASTEXITCODE
    $lines = Get-Content -LiteralPath $log
    Write-Host "$Label exit=$code"
    return [pscustomobject]@{
        Name = $Label
        Exit = $code
        Attempts = @($lines | Where-Object { $_.StartsWith($startup) })
        Actions = @($lines | Where-Object { $_ -match '^Toolbar UIA (regular|overflow|replacement):' })
        Lines = @($lines)
    }
}

function Assert-Recovered($Run, [int]$MinRetries) {
    if ($Run.Exit -ne 0 -or $Run.Actions.Count -ne 3 -or
        $Run.Attempts.Count -lt $MinRetries -or $Run.Attempts.Count -gt 2) {
        throw "Unexpected $($Run.Name) result; see $out/$($Run.Name).log"
    }
    for ($i = 0; $i -lt $Run.Attempts.Count; ++$i) {
        if ($Run.Attempts[$i] -cne "$startup $($i + 1): HRESULT 80004005") {
            throw "Unexpected retry in $($Run.Name)"
        }
    }
}

$oldTmp, $oldTemp = $env:TMP, $env:TEMP
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $env:TMP = $env:TEMP = "$out/tmp"
    & gcc -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type `
        -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 '@config/includes.rsp' -o $exe `
        tests/xui/xui_toolbar_win32_accessibility_test.c tests/xui/xui_test_proxy.c `
        $sdkFiles[1] -lm -luser32 -lole32 -loleaut32 *> "$out/build.log"
    if ($LASTEXITCODE -ne 0) { throw "Test build failed; see $out/build.log" }

    $live = @(for ($i = 1; $i -le $LiveRuns; ++$i) {
        $run = Invoke-Probe "live-$i"
        Assert-Recovered $run 0
        $run
    })
    $transient = Invoke-Probe 'transient' @('--inject-startup-e-fail')
    Assert-Recovered $transient 1
    if (($transient.Actions -join "`n") -cne ($live[0].Actions -join "`n")) {
        throw 'Toolbar action results changed after startup recovery'
    }

    $persistent = Invoke-Probe 'persistent' @('--inject-startup-e-fail-always')
    $expected = @(1..3 | ForEach-Object { "$startup ${_}: HRESULT 80004005" })
    if ($persistent.Exit -ne 1 -or $persistent.Actions.Count -ne 0 -or
        ($persistent.Attempts -join "`n") -cne ($expected -join "`n")) {
        throw 'Persistent E_FAIL did not stop at the third attempt'
    }
    $other = Invoke-Probe 'other-error' @('--inject-startup-other-error')
    if ($other.Exit -ne 1 -or $other.Actions.Count -ne 0 -or $other.Attempts.Count -ne 1 -or
        $other.Attempts[0] -cne "$startup 1: HRESULT 80070005") {
        throw 'Non-E_FAIL HRESULT did not abort immediately'
    }
    $empty = Invoke-Probe 'null-host' @('--inject-startup-null-host')
    if ($empty.Exit -ne 1 -or $empty.Actions.Count -ne 0 -or $empty.Attempts.Count -ne 0 -or
        !($empty.Lines -match '^Toolbar UIA line \d+: host != NULL$')) {
        throw 'A successful HRESULT with a null host did not fail its assertion'
    }
    ($live + @($transient, $persistent, $other, $empty)) |
        Select-Object Name, Exit, @{n='StartupFailureCount';e={$_.Attempts.Count}},
            @{n='ActionStages';e={$_.Actions.Count}} |
        Export-Csv -LiteralPath "$out/results.csv" -NoTypeInformation
    if (Compare-Object $sdkHashes (Get-FileHash -LiteralPath $sdkFiles) -Property Path, Hash) {
        throw 'SDK inputs changed during the audit'
    }
} finally {
    $env:TMP, $env:TEMP = $oldTmp, $oldTemp
    Pop-Location
}
