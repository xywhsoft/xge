param(
    [Parameter(Mandatory = $true)][string]$BaselineDllDir,
    [Parameter(Mandatory = $true)][string]$FixedDllDir,
    [int[]]$Megabytes = @(4, 16)
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$baseline = (Resolve-Path -LiteralPath $BaselineDllDir).Path
$fixed = (Resolve-Path -LiteralPath $FixedDllDir).Path
$audit = 'xui_terminal_interaction_audit_test'
$perf = 'xui_terminal_large_perf_test'
$tests = @($audit, 'xui_terminal_test', 'xui_terminal_parser_test', 'xui_terminal_newline_test',
    'xui_terminal_theme_test', $perf)

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $out = (New-Item -ItemType Directory -Path ('build/terminal-audit-run-' + [guid]::NewGuid().ToString('N'))).FullName
    Write-Host "Terminal audit logs: $out"
    $flags = @('-O2', '-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $libs = @((Join-Path $baseline 'xge.lib'), '-lm', '-lws2_32', '-liphlpapi', '-lgdi32',
        '-luser32', '-lshell32', '-lopengl32', '-lole32', '-loleaut32', '-lwinmm', '-lavrt')
    foreach ($test in $tests) {
        $exe = Join-Path $out "$test.exe"
        & gcc @flags -o $exe "tests/xui/$test.c" tests/xui/xui_test_proxy.c @libs
        if ($LASTEXITCODE -ne 0) { throw "Compile failed: $test ($LASTEXITCODE)" }
    }

    $failures = @()
    foreach ($variant in @('baseline', 'fixed')) {
        $runDir = (New-Item -ItemType Directory -Path (Join-Path $out $variant)).FullName
        $dllDir = if ($variant -eq 'baseline') { $baseline } else { $fixed }
        Copy-Item -LiteralPath (Join-Path $dllDir 'xge.dll') -Destination $runDir
        foreach ($test in $tests) {
            $exe = Join-Path $runDir "$test.exe"
            Copy-Item -LiteralPath (Join-Path $out "$test.exe") -Destination $exe
            $sizes = if ($test -eq $perf) { $Megabytes } else { @(0) }
            foreach ($size in $sizes) {
                $arguments = @()
                $name = $test
                if ($test -eq $perf) { $arguments = @($size); $name = "$test-$size" }
                Write-Host "[$variant] $name"
                $log = Join-Path $runDir "$name.log"
                Push-Location $runDir
                try {
                    & $exe @arguments 2>&1 | Tee-Object -FilePath $log
                    $status = $LASTEXITCODE
                } finally { Pop-Location }
                if ($status -ne 0) {
                    $knownTripleClick = $test -eq 'xui_terminal_test' -and
                        (Get-Content -Raw -LiteralPath $log).Trim() -eq 'xui_terminal_test failed: triple click selects row'
                    if ($variant -eq 'baseline' -and $status -eq 1 -and ($test -eq $audit -or $knownTripleClick)) {
                        Write-Host 'Baseline regression reproduced.'
                    } else {
                        $failures += "$variant $name ($status)"
                    }
                }
            }
        }
    }
    if ($failures.Count -ne 0) { throw ($failures -join '; ') }
} finally { Pop-Location }
