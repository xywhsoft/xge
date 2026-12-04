param(
    [string]$BaselineDllDir = (Join-Path $PSScriptRoot '../../build/audit-r148/combined'),
    [ValidateRange(1, 30)][int]$Runs = 5
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$baselineDir = (Resolve-Path -LiteralPath $BaselineDllDir).Path
$dllPath = Join-Path $baselineDir 'xge.dll'
$rspPath = Join-Path $baselineDir 'link.rsp'
$baseLib = Join-Path $baselineDir 'xge.lib'
$cc = (Get-Command gcc -CommandType Application).Source
$oldTmp = $env:TMP
$oldTemp = $env:TEMP
$oldTmpDir = $env:TMPDIR

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $build = New-Item -ItemType Directory -Force -Path 'build/audit-r149-terminal'
    $out = (New-Item -ItemType Directory -Path (Join-Path $build.FullName ('run-' + [guid]::NewGuid().ToString('N')))).FullName
    Write-Host "Terminal ConPTY audit: $out"
    $base = (New-Item -ItemType Directory -Path (Join-Path $out 'baseline')).FullName
    $candidate = (New-Item -ItemType Directory -Path (Join-Path $out 'candidate')).FullName
    $env:TMP = $env:TEMP = $env:TMPDIR = (New-Item -ItemType Directory -Path (Join-Path $out 'tmp')).FullName
    $overlay = "$candidate/src_xui_controls_xui_terminal.c.o".Replace('\', '/')
    $newDll = "$candidate/xge.dll".Replace('\', '/')
    $newLib = "$candidate/xge.lib".Replace('\', '/')
    $link = Join-Path $candidate 'link.rsp'
    $exeName = 'xui_terminal_win32_conpty_queue_test.exe'
    $flags = @('-O2', '-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $defines = @('-DXGE_BUILD_DLL', '-DXUI_BUILD_DLL', '-DBUILD_DLL', '-DXGE_BUILD_PROFILE=0',
        '-DXGE_ENABLE_HARFBUZZ=1')
    $baselineFiles = Get-FileHash -LiteralPath $dllPath, $rspPath, $baseLib
    & $cc @flags @defines -c src/xui/controls/xui_terminal.c -o $overlay
    if ($LASTEXITCODE -ne 0) { throw "Terminal overlay compile failed ($LASTEXITCODE)" }

    # Keep every round148 input except the Terminal TU and redirect both link outputs.
    $rsp = Get-Content -LiteralPath $rspPath
    $dllArg = '"' + $dllPath.Replace('\', '/') + '"'
    $libArg = '"-Wl,--out-implib,' + $baseLib.Replace('\', '/') + '"'
    $terminalPattern = '/src_xui_controls_xui_terminal\.c\.o"$'
    if (@($rsp -cmatch $terminalPattern).Count -ne 1 -or
        @($rsp -ceq $dllArg).Count -ne 1 -or @($rsp -ceq $libArg).Count -ne 1) {
        throw 'Unexpected round148 link response; no DLL was relinked'
    }
    $rsp | ForEach-Object {
        if ($_ -cmatch $terminalPattern) { '"' + $overlay + '"' }
        elseif ($_ -ceq $dllArg) { '"' + $newDll + '"' }
        elseif ($_ -ceq $libArg) { '"-Wl,--out-implib,' + $newLib + '"' }
        else { $_ }
    } | Set-Content -LiteralPath $link -Encoding ascii
    & $cc "@$link"
    if ($LASTEXITCODE -ne 0) { throw "Terminal overlay link failed ($LASTEXITCODE)" }

    Copy-Item -LiteralPath $dllPath -Destination $base
    $test = Join-Path $base $exeName
    $sources = @('tests/xui/xui_terminal_win32_conpty_queue_test.c', 'tests/xui/xui_test_proxy.c')
    & $cc @flags -Werror -o $test @sources $baseLib
    if ($LASTEXITCODE -ne 0) { throw "ConPTY fixture compile failed ($LASTEXITCODE)" }
    Copy-Item -LiteralPath $test -Destination $candidate
    $artifacts = Get-FileHash -LiteralPath @((Join-Path $base 'xge.dll'), $newDll, $link, $overlay,
        $test, (Join-Path $candidate $exeName))
    @($baselineFiles) + @($artifacts) | Export-Csv (Join-Path $out 'sha256.csv') -NoTypeInformation
    if ($artifacts[0].Hash -ne $baselineFiles[0].Hash -or $artifacts[4].Hash -ne $artifacts[5].Hash) {
        throw 'Baseline DLL copy or shared fixture differs'
    }

    $results = foreach ($run in 1..$Runs) {
        foreach ($variant in @('baseline', 'candidate')) {
            $dir = Join-Path $out $variant
            $log = Join-Path $dir "run-$run.log"
            $err = Join-Path $dir "run-$run.stderr.log"
            $launch = @{ FilePath = Join-Path $dir $exeName; WorkingDirectory = $dir; WindowStyle = 'Hidden';
                PassThru = $true; RedirectStandardOutput = $log; RedirectStandardError = $err }
            $process = Start-Process @launch
            try {
                if (!$process.WaitForExit(40000)) {
                    $process.Kill()
                    $process.WaitForExit()
                    throw "Timed out: $variant run $run"
                }
                $code = $process.ExitCode
            } finally { $process.Dispose() }
            $expected = if ($variant -eq 'baseline') { 2 } else { 0 }
            Write-Host "[$variant run $run] exit=$code (expected=$expected)"
            Get-Content -LiteralPath $log, $err | Write-Host
            [pscustomobject]@{ Variant = $variant; Run = $run; Exit = $code; Expected = $expected }
        }
    }
    $results | Export-Csv (Join-Path $out 'results.csv') -NoTypeInformation
    foreach ($original in $baselineFiles) {
        if ($original.Hash -ne (Get-FileHash -LiteralPath $original.Path).Hash) {
            throw "Baseline changed: $($original.Path)"
        }
    }
    if ($results | Where-Object { $_.Exit -ne $_.Expected }) {
        throw 'Unexpected ConPTY audit result (exit 1 is a fixture failure; exit 2 is a budget mismatch)'
    }
} finally {
    $env:TMP = $oldTmp
    $env:TEMP = $oldTemp
    $env:TMPDIR = $oldTmpDir
    Pop-Location
}
