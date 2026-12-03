#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$VerifiedDir,
    [ValidateSet(111, 112)][int]$BaselineRound = 111
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$inputs = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", "$sdk/source/include/xui.h"
$pinnedHash = @{
    111 = '7B7B89AEF9F9F7BFE7DD88123797C335A168135FE936FA937648DE57F37EAE8E'
    112 = 'E8BAAF93DDA3D881B49A878E227060CDCA3540D1B43580AA65BB0B7F100A7BA0'
}[$BaselineRound]
if ($inputs[0].Hash -ne $pinnedHash) {
    throw "Expected the pinned R$BaselineRound DLL"
}
$baseline = "$out/baseline"
$candidate = "$out/candidate"
$object = 'src_xui_controls_xui_property_grid.c.o'
$test = 'xui_property_grid_win32_uia_test'
$neighbors = @()
if ($VerifiedDir) {
    $verified = (Resolve-Path -LiteralPath $VerifiedDir).Path.Replace('\', '/')
    $neighbors = @('xui_property_grid_test', 'xui_property_grid_category_release_test',
        'xui_property_grid_editor_transition_test', 'xui_property_grid_projection_font_test',
        'xui_property_grid_win32_activation_test', 'xui_property_grid_win32_projection_activation_test')
    $inputs += Get-FileHash -LiteralPath ($neighbors | ForEach-Object { "$verified/$_.exe" })
}
$rsp = Get-Content -LiteralPath "$sdk/link.rsp"
$old = @($rsp | ForEach-Object { $_.Trim('"') } | Where-Object { [IO.Path]::GetFileName($_) -eq $object })
if ($old.Count -ne 1) { throw 'Expected one baseline PropertyGrid object' }
$inputs += Get-FileHash -LiteralPath $old[0]
New-Item -ItemType Directory -Path "$out/tmp", $baseline, $candidate | Out-Null
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline
$savedTemp = @($env:TMP, $env:TEMP, $env:TMPDIR)
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"

function Get-NamedExports([string]$Path) {
    $dump = & objdump -p $Path
    if ($LASTEXITCODE -ne 0) { throw "Could not read exports: $Path" }
    $dump | Where-Object { $_ -match '^Ordinal Base\s+\d+\s*$' }
    $i = 0
    while ($i -lt $dump.Count -and $dump[$i] -notmatch '^\[Ordinal/Name Pointer\] Table') { ++$i }
    if ($i -eq $dump.Count) { throw "Export table missing: $Path" }
    ++$i
    if ($dump[$i] -match '^\s+Ordinal\s+Hint Name\s*$') { ++$i }
    for (; $i -lt $dump.Count -and $dump[$i] -match '^\s*\[\s*(\d+)\]\s+(?:\+base\[\s*\d+\]\s+[\da-fA-F]+\s+)?(\S+)\s*$'; ++$i) {
        '[{0}] {1}' -f $Matches[1], $Matches[2]
    }
}

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $inputs += Get-FileHash -LiteralPath src/xui/controls/xui_property_grid.c, "tests/xui/$test.c", tests/xui/xui_test_proxy.c
    $inputs | Export-Csv -NoTypeInformation -LiteralPath "$out/input-sha256.csv"
    $snapshotIncludes = foreach ($line in Get-Content config/includes.rsp) {
        if ($line -match '^-I(include|src/.+)$' -and (Test-Path -LiteralPath "$sdk/source/$($Matches[1])")) {
            "-I$sdk/source/$($Matches[1])"
        }
    }
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0') +
        @($snapshotIncludes) + '@config/includes.rsp'
    & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
        -c src/xui/controls/xui_property_grid.c -o "$candidate/$object"
    if ($LASTEXITCODE -ne 0) { throw 'PropertyGrid object build failed' }
    $replace = @{
        $old[0] = "$candidate/$object"
        "$sdk/xge.dll" = "$candidate/xge.dll"
        "-Wl,--out-implib,$sdk/xge.lib" = "-Wl,--out-implib,$candidate/xge.lib"
    }
    $seen = @{}
    $link = foreach ($line in $rsp) {
        $argument = $line.Trim('"')
        if ($replace.ContainsKey($argument)) {
            $seen[$argument]++
            '"{0}"' -f $replace[$argument]
        } else { $line }
    }
    foreach ($argument in $replace.Keys) {
        if ($seen[$argument] -ne 1) { throw "Expected one link entry for $argument" }
    }
    Set-Content -LiteralPath "$candidate/link.rsp" -Value $link -Encoding ascii
    & gcc "@$candidate/link.rsp"
    if ($LASTEXITCODE -ne 0) { throw 'Candidate link failed' }
    (Get-FileHash -LiteralPath "$candidate/$object", "$candidate/xge.dll", "$candidate/xge.lib") |
        Export-Csv -NoTypeInformation -LiteralPath "$out/candidate-sha256.csv"
    $oldExports = @(Get-NamedExports "$baseline/xge.dll")
    $newExports = @(Get-NamedExports "$candidate/xge.dll")
    if ($oldExports.Count -le 1 -or ($oldExports -join "`n") -cne ($newExports -join "`n")) {
        throw 'Named exports or ordinals changed'
    }
    $newExports | Set-Content -LiteralPath "$out/named-exports.txt"
    Write-Host "Matched $($newExports.Count - 1) named exports and ordinals"

    & gcc @flags "tests/xui/$test.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" -o "$baseline/$test.exe" `
        '-Wl,--no-insert-timestamp' -lole32 -loleaut32 -luser32
    if ($LASTEXITCODE -ne 0) { throw 'Win32 UIA test build failed' }
    $exes = @("$baseline/$test.exe") + @($neighbors | ForEach-Object { "$verified/$_.exe" })
    $exeHashes = @{}
    foreach ($exe in $exes) {
        $exeHashes[[IO.Path]::GetFileName($exe)] = (Get-FileHash -LiteralPath $exe).Hash
        if ($exe -ne "$baseline/$test.exe") { Copy-Item -LiteralPath $exe -Destination $baseline }
        Copy-Item -LiteralPath $exe -Destination $candidate
    }
    $results = foreach ($dir in @($baseline, $candidate)) {
        $dllHash = (Get-FileHash -LiteralPath "$dir/xge.dll").Hash
        if ($dir -eq $baseline -and $dllHash -ne $inputs[0].Hash) { throw 'Baseline DLL copy differs' }
        Push-Location -LiteralPath $dir
        try {
            foreach ($name in @($test) + $neighbors) {
                $hash = (Get-FileHash -LiteralPath "$dir/$name.exe").Hash
                if ($hash -ne $exeHashes["$name.exe"]) { throw "Executable differs: $dir/$name.exe" }
                & ".\$name.exe" 2>&1 | Set-Content -LiteralPath "$dir/$name.log"
                $code = $LASTEXITCODE
                $summary = Get-Content -LiteralPath "$dir/$name.log" -Tail 1
                $expected = if ($dir -eq $baseline -and $name -eq $test) { 2 } else { 0 }
                if ($expected -eq 2 -and $BaselineRound -eq 112 -and
                    ($summary -notmatch ': \d+ checks, 1 regressions$' -or
                     (Select-String -LiteralPath "$dir/$name.log" -Pattern '^FAIL line .*: expand != NULL$').Count -ne 1)) {
                    Write-Warning "R112 did not isolate the missing disclosure pattern; inspect $dir/$name.log"
                    $expected = -1
                }
                Write-Host "[$([IO.Path]::GetFileName($dir))] $name exit=$code $summary"
                [pscustomobject]@{ Run = [IO.Path]::GetFileName($dir); Test = $name; ExeSHA256 = $hash;
                    DllSHA256 = $dllHash; Exit = $code; Expected = $expected; Summary = $summary }
            }
        } finally { Pop-Location }
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    foreach ($inputFile in $inputs) {
        if ((Get-FileHash -LiteralPath $inputFile.Path).Hash -ne $inputFile.Hash) {
            throw "Baseline input changed: $($inputFile.Path)"
        }
    }
    if ($results | Where-Object { $_.Exit -ne $_.Expected }) { exit 1 }
} finally {
    Pop-Location
    $env:TMP, $env:TEMP, $env:TMPDIR = $savedTemp
}
exit 0
