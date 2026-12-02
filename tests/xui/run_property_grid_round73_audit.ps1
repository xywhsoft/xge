#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$VerifiedDir,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Compiler = 'gcc',
    [string]$Objdump = 'objdump'
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$verified = (Resolve-Path -LiteralPath $VerifiedDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$baseline = "$out/baseline"
$candidate = "$out/candidate"
$object = 'src_xui_controls_xui_property_grid.c.o'
$test = 'xui_property_grid_editor_transition_test'
$neighbors = @('xui_property_grid_test', 'xui_property_grid_projection_font_test', 'xui_grid_focus_test',
    'xui_table_grid_test', 'xui_table_grid_target_test', 'xui_table_provider_lifetime_test',
    'xui_popup_focus_test', 'xui_edit_contract_test')
$link = Get-Content -LiteralPath "$sdk/link.rsp"
$old = @($link | ForEach-Object { $_.Trim('"') } | Where-Object { [IO.Path]::GetFileName($_) -eq $object })
if ($old.Count -ne 1) { throw 'Expected one baseline PropertyGrid link object' }
$inputs = Get-FileHash -LiteralPath (@("$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", $old[0]) +
    @($neighbors | ForEach-Object { "$verified/$_.exe" }))
New-Item -ItemType Directory -Path "$out/tmp", $baseline, $candidate | Out-Null
$inputs | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-sha256.csv"
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline
if ((Get-FileHash -LiteralPath "$baseline/xge.dll").Hash -ne $inputs[0].Hash) { throw 'Baseline DLL copy differs' }

function Get-NamedExports([string]$Path) {
    $dump = & $Objdump -p $Path
    if ($LASTEXITCODE -ne 0) { throw "Could not read exports: $Path" }
    $ordinalBase = @($dump | Where-Object { $_ -match '^Ordinal Base\s+\d+\s*$' })
    $i = 0
    while ($i -lt $dump.Count -and $dump[$i] -notmatch '^\[Ordinal/Name Pointer\] Table') { ++$i }
    if ($ordinalBase.Count -ne 1 -or $i -eq $dump.Count) { throw "Missing export table: $Path" }
    $ordinalBase[0].Trim()
    ++$i
    if ($dump[$i] -match '^\s+Ordinal\s+Hint Name\s*$') { ++$i }
    for (; $i -lt $dump.Count -and $dump[$i] -match '^\s*\[\s*(\d+)\]\s+(?:\+base\[\s*\d+\]\s+[\da-fA-F]+\s+)?(\S+)\s*$'; ++$i) {
        '[{0}] {1}' -f $Matches[1], $Matches[2]
    }
}

$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
    '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', "-I$out/include", '@config/includes.rsp')
$savedTemp = @($env:TMP, $env:TEMP, $env:TMPDIR)
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    # Do not compile against concurrent changes in the public header.
    & git archive --format=tar "--output=$out/tmp/header.tar" a833bebf include/xui.h
    if ($LASTEXITCODE -ne 0) { throw 'Could not archive the baseline header' }
    & tar -xf "$out/tmp/header.tar" -C $out
    if ($LASTEXITCODE -ne 0) { throw 'Could not extract the baseline header' }

    & $Compiler @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
        -c src/xui/controls/xui_property_grid.c -o "$candidate/$object"
    if ($LASTEXITCODE -ne 0) { throw 'Candidate PropertyGrid compilation failed' }
    $replace = @{
        $old[0] = "$candidate/$object"
        "$sdk/xge.dll" = "$candidate/xge.dll"
        "-Wl,--out-implib,$sdk/xge.lib" = "-Wl,--out-implib,$candidate/xge.lib"
    }
    $seen = @{}
    $rsp = foreach ($line in $link) {
        $argument = $line.Trim('"')
        if ($replace.ContainsKey($argument)) {
            $seen[$argument]++
            '"{0}"' -f $replace[$argument]
        } else { $line }
    }
    foreach ($entry in $replace.Keys) {
        if ($seen[$entry] -ne 1) { throw "Expected one link entry for $entry" }
    }
    Set-Content -LiteralPath "$candidate/link.rsp" -Value $rsp -Encoding ascii
    & $Compiler "@$candidate/link.rsp"
    if ($LASTEXITCODE -ne 0) { throw 'Candidate DLL link failed' }
    Get-FileHash -LiteralPath "$baseline/xge.dll", "$candidate/xge.dll", "$candidate/xge.lib", "$candidate/$object" |
        Export-Csv -NoTypeInformation -LiteralPath "$out/production-sha256.csv"

    $baseExports = @(Get-NamedExports "$baseline/xge.dll")
    $candidateExports = @(Get-NamedExports "$candidate/xge.dll")
    if ($baseExports.Count -lt 2 -or ($baseExports -join "`n") -cne ($candidateExports -join "`n")) {
        throw 'Named exports or ordinals changed'
    }
    $candidateExports | Set-Content -LiteralPath "$out/named-exports.txt" -Encoding ascii
    Write-Host "Matched $($baseExports.Count - 1) named exports and their ordinals"

    $exe = "$baseline/$test.exe"
    & $Compiler @flags "tests/xui/$test.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" -o $exe `
        '-Wl,--no-insert-timestamp' -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
    if ($LASTEXITCODE -ne 0) { throw 'Test compilation failed' }
    $exeHash = (Get-FileHash -LiteralPath $exe).Hash
    Copy-Item -LiteralPath $exe -Destination $candidate
    foreach ($neighbor in $neighbors) {
        Copy-Item -LiteralPath "$verified/$neighbor.exe" -Destination $baseline
        Copy-Item -LiteralPath "$verified/$neighbor.exe" -Destination $candidate
    }

    $results = foreach ($dir in @($baseline, $candidate)) {
        $dllHash = (Get-FileHash -LiteralPath "$dir/xge.dll").Hash
        Push-Location -LiteralPath $dir
        try {
            foreach ($name in @($test) + $neighbors) {
                $hash = (Get-FileHash -LiteralPath "$dir/$name.exe").Hash
                $expectedHash = if ($name -eq $test) { $exeHash } else {
                    ($inputs | Where-Object { [IO.Path]::GetFileName($_.Path) -eq "$name.exe" }).Hash
                }
                if ($hash -ne $expectedHash) { throw "Test executable changed: $dir/$name.exe" }
                & ".\$name.exe" 2>&1 | Set-Content -LiteralPath "$dir/$name.log"
                $code = $LASTEXITCODE
                $lastLine = Get-Content -LiteralPath "$dir/$name.log" -Tail 1
                $expected = if ($name -eq $test -and $dir -eq $baseline) { 1 } else { 0 }
                $matched = $code -eq $expected
                if ($name -eq $test) {
                    $failures = if ($dir -eq $baseline) { 15 } else { 0 }
                    $matched = $matched -and $lastLine -ceq "PropertyGrid editor transitions: 274 checks, $failures failures"
                }
                Write-Host "[$([IO.Path]::GetFileName($dir))] $name exit=$code $lastLine"
                [pscustomobject]@{ Run = [IO.Path]::GetFileName($dir); Test = $name; ExeSHA256 = $hash;
                    DllSHA256 = $dllHash; Exit = $code; Expected = $expected; Matched = $matched; Summary = $lastLine }
            }
        } finally { Pop-Location }
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    foreach ($inputFile in $inputs) {
        if ($inputFile.Hash -ne (Get-FileHash -LiteralPath $inputFile.Path).Hash) { throw "Baseline input changed: $($inputFile.Path)" }
    }
    if ($results | Where-Object { !$_.Matched }) { exit 1 }
} finally {
    Pop-Location
    $env:TMP, $env:TEMP, $env:TMPDIR = $savedTemp
}
exit 0
