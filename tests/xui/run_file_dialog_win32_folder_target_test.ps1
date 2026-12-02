param(
    [Parameter(Mandatory)][string]$SdkDir,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$BaselineDir
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$probe = 'xui_file_dialog_win32_folder_target_test'
$runs = @([pscustomobject]@{ Name = 'candidate'; Sdk = (Resolve-Path -LiteralPath $SdkDir).Path; Expected = 0 })
if ($BaselineDir) {
    $runs = @([pscustomobject]@{ Name = 'baseline'; Sdk = (Resolve-Path -LiteralPath $BaselineDir).Path; Expected = 2 }) + $runs
}

New-Item -ItemType Directory -Path "$out/tmp" | Out-Null
$oldTmp, $oldTemp, $oldTmpDir = $env:TMP, $env:TEMP, $env:TMPDIR
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $lib = Join-Path $runs[0].Sdk 'xge.lib'
    & gcc -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type `
        -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 '@config/includes.rsp' "tests/xui/$probe.c" tests/xui/xui_test_proxy.c `
        $lib -o "$out/$probe.exe" '-Wl,--no-insert-timestamp' -lm -lws2_32 -liphlpapi -lgdi32 -luser32 `
        -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
    if ($LASTEXITCODE) { throw 'Folder target probe build failed' }

    $hash = (Get-FileHash -LiteralPath "$out/$probe.exe").Hash
    $results = foreach ($run in $runs) {
        $dir = "$out/$($run.Name)"
        New-Item -ItemType Directory -Path $dir | Out-Null
        Copy-Item -LiteralPath "$out/$probe.exe", (Join-Path $run.Sdk 'xge.dll') -Destination $dir
        if ((Get-FileHash -LiteralPath "$dir/$probe.exe").Hash -ne $hash) { throw "Probe copy differs: $dir" }
        Push-Location -LiteralPath $dir
        try {
            & "./$probe.exe" 2>&1 | Tee-Object -FilePath "$dir/$probe.log" | Out-Host
            $code = $LASTEXITCODE
        } finally { Pop-Location }
        [pscustomobject]@{ Run = $run.Name; ExeSHA256 = $hash; DllSHA256 = (Get-FileHash -LiteralPath "$dir/xge.dll").Hash;
            Exit = $code; Expected = $run.Expected }
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    if ($results | Where-Object { $_.Exit -ne $_.Expected }) { throw "Unexpected probe exit; see $out/results.csv" }
} finally {
    Pop-Location
    $env:TMP, $env:TEMP, $env:TMPDIR = $oldTmp, $oldTemp, $oldTmpDir
}
