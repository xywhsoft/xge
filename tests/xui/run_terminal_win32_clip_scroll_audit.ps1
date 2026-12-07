param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$BaselineOnly
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Use a new output directory: $out" }
$revision = '5976571a1834d35f24b0dcc7f4f0968eafe89255'
$probe = 'xui_terminal_win32_accessibility_test'
$testSource = "tests/xui/$probe.c"
$unit = 'src/xui/controls/xui_terminal.c'
$implementation = 'src/xui/controls/xui_terminal_accessible.inc'
$object = 'src_xui_controls_xui_terminal.c.o'
$baseline = "$out/baseline"
$candidate = "$out/candidate"
$source = "$out/source"
$oldTmp = $env:TMP
$oldTemp = $env:TEMP
$oldTmpDir = $env:TMPDIR
$names = @($probe)
if (-not $BaselineOnly) {
    $names += 'xui_terminal_win32_scroll_selection_test', 'xui_terminal_win32_resize_selection_test',
        'xui_terminal_win32_mouse_wheel_test', 'xui_terminal_interaction_audit_test', 'xui_terminal_viewport_hit_test'
}

function Invoke-Logged([string]$Program, [string[]]$Arguments, [string]$Log) {
    "${Program} $($Arguments -join ' ')" | Set-Content -LiteralPath $Log
    & $Program @Arguments 2>&1 | ForEach-Object { "$_" } | Tee-Object -FilePath $Log -Append | Out-Host
    return $LASTEXITCODE
}

New-Item -ItemType Directory -Path $baseline, $source, "$out/tmp" | Out-Null
$inputs = @("$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp")
if (-not $BaselineOnly) {
    New-Item -ItemType Directory -Path $candidate | Out-Null
    $inputs += Get-Content -LiteralPath "$sdk/link.rsp" | ForEach-Object { $_.Trim('"') } |
        Where-Object { $_ -match '\.o$' }
}
$inputHashes = Get-FileHash -LiteralPath $inputs
$inputHashes | Export-Csv -NoTypeInformation -Path "$out/input-sha256.csv"
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline
if ($inputHashes[0].Hash -ne (Get-FileHash -LiteralPath "$baseline/xge.dll").Hash) { throw 'Baseline copy differs' }

$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
Push-Location $source
try {
    $revision | Set-Content -LiteralPath "$out/source-revision.txt" -Encoding ascii
    if ((Invoke-Logged git @('-C', $repo, 'archive', '--format=tar', '-o', "$out/source.tar", $revision,
            'config', 'include', 'src', 'extlibs', 'modules', 'tests') "$out/archive.log") -ne 0 -or
        (Invoke-Logged tar @('-xf', "$out/source.tar") "$out/extract.log") -ne 0) { throw 'Clean source extraction failed' }
    Copy-Item -LiteralPath (Join-Path $repo $testSource) -Destination $testSource
    if (-not $BaselineOnly) { Copy-Item -LiteralPath (Join-Path $repo $implementation) -Destination $implementation }
    Get-FileHash -LiteralPath "$out/source.tar", $unit, $implementation, $testSource, "$PSScriptRoot/$($MyInvocation.MyCommand.Name)" |
        Export-Csv -NoTypeInformation -Path "$out/source-sha256.csv"
    if ((Invoke-Logged gcc @('--version') "$out/compiler.log") -ne 0) { throw 'Compiler unavailable' }
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')

    if (-not $BaselineOnly) {
        $compile = $flags + @('-DXGE_BUILD_DLL', '-DXUI_BUILD_DLL', '-DBUILD_DLL', '-DXGE_BUILD_PROFILE=0',
            '-DXGE_ENABLE_HARFBUZZ=1', '-c', $unit, '-o', "$candidate/$object")
        if ((Invoke-Logged gcc $compile "$out/terminal-compile.log") -ne 0) { throw 'Terminal object build failed' }
        $seen = @{}
        $response = foreach ($line in Get-Content -LiteralPath "$sdk/link.rsp") {
            $argument = $line.Trim('"')
            if ($argument -like "*/$object") {
                $seen['object']++
                '"{0}/{1}"' -f $candidate, $object
            } elseif ($argument -eq "$sdk/xge.dll") {
                $seen['dll']++
                '"{0}/xge.dll"' -f $candidate
            } elseif ($argument -eq "-Wl,--out-implib,$sdk/xge.lib") {
                $seen['lib']++
                '"-Wl,--out-implib,{0}/xge.lib"' -f $candidate
            } else { $line }
        }
        foreach ($entry in 'object', 'dll', 'lib') {
            if ($seen[$entry] -ne 1) { throw "Expected one baseline link entry for $entry" }
        }
        Set-Content -LiteralPath "$candidate/link.rsp" -Value $response -Encoding ascii
        if ((Invoke-Logged gcc @("@$candidate/link.rsp") "$out/link.log") -ne 0) { throw 'Candidate link failed' }
    }

    foreach ($name in $names) {
        $compile = $flags + @("tests/xui/$name.c", 'tests/xui/xui_test_proxy.c', "$sdk/xge.lib", '-o',
            "$baseline/$name.exe", '-Wl,--no-insert-timestamp', '-lm', '-lws2_32', '-liphlpapi', '-lgdi32',
            '-luser32', '-lshell32', '-lopengl32', '-lole32', '-loleaut32', '-lwinmm', '-lavrt')
        if ((Invoke-Logged gcc $compile "$out/$name.build.log") -ne 0) { throw "Test build failed: $name" }
        if (-not $BaselineOnly) {
            Copy-Item -LiteralPath "$baseline/$name.exe" -Destination $candidate
            if ((Get-FileHash -LiteralPath "$baseline/$name.exe").Hash -ne
                (Get-FileHash -LiteralPath "$candidate/$name.exe").Hash) { throw "Executables differ: $name" }
        }
    }

    $runs = if ($BaselineOnly) { @($baseline) } else { @($baseline, $candidate) }
    $results = foreach ($name in $names) {
        $rounds = if ($name -eq $probe -and -not $BaselineOnly) { 1..3 } else { @(1) }
        foreach ($round in $rounds) {
            foreach ($run in $runs) {
                $expected = if ($run -eq $baseline -and $name -eq $probe) { 1 } else { 0 }
                Push-Location $run
                try { $code = Invoke-Logged "$run/$name.exe" @() "$run/$name-$round.log" }
                finally { Pop-Location }
                Write-Host "$(Split-Path -Leaf $run)/$name round=$round exit=$code expected=$expected"
                [pscustomobject]@{ Test = $name; Run = Split-Path -Leaf $run; Round = $round; Exit = $code;
                    Expected = $expected; ExeSHA256 = (Get-FileHash -LiteralPath "$run/$name.exe").Hash;
                    DllSHA256 = (Get-FileHash -LiteralPath "$run/xge.dll").Hash }
            }
        }
    }
    $results | Export-Csv -NoTypeInformation -Path "$out/results.csv"
    foreach ($file in $inputHashes) {
        if ($file.Hash -ne (Get-FileHash -LiteralPath $file.Path).Hash) { throw "Baseline input changed: $($file.Path)" }
    }
    if ($results | Where-Object { $_.Exit -ne $_.Expected }) { exit 1 }
} finally {
    Pop-Location
    $env:TMP = $oldTmp
    $env:TEMP = $oldTemp
    $env:TMPDIR = $oldTmpDir
}
exit 0
