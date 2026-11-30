param(
    [Parameter(Mandatory = $true)][string]$BaselineDllDir,
    [Parameter(Mandatory = $true)][string]$CandidateDllDir
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$baseline = (Resolve-Path -LiteralPath $BaselineDllDir).Path
$candidate = (Resolve-Path -LiteralPath $CandidateDllDir).Path
if ($baseline -eq $candidate) { throw 'Pass separate baseline and candidate DLL directories.' }

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $out = (New-Item -ItemType Directory -Path ('build/menu-interaction-run-' + [guid]::NewGuid().ToString('N'))).FullName
    $name = 'xui_menu_interaction_audit_test'
    $exe = Join-Path $out "$name.exe"
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $libs = @((Join-Path $baseline 'xge.lib'), '-lm', '-lws2_32', '-liphlpapi', '-lgdi32',
        '-luser32', '-lshell32', '-lopengl32', '-lole32', '-lwinmm', '-lavrt')
    & gcc @flags -o $exe "tests/xui/$name.c" tests/xui/xui_test_proxy.c @libs
    if ($LASTEXITCODE -ne 0) { throw "Compile failed ($LASTEXITCODE)." }
    Write-Host "Logs: $out"
    Write-Host "Test EXE SHA256: $((Get-FileHash -LiteralPath $exe).Hash)"

    $failed = @()
    foreach ($variant in 'baseline', 'candidate') {
        $run = (New-Item -ItemType Directory -Path (Join-Path $out $variant)).FullName
        $dll = if ($variant -eq 'baseline') { $baseline } else { $candidate }
        Copy-Item -LiteralPath $exe, (Join-Path $dll 'xge.dll') -Destination $run
        Push-Location $run
        try {
            foreach ($mode in 'xui', 'win32') {
                [string[]]$arguments = if ($mode -eq 'win32') { @('--win32') } else { @() }
                Write-Host "=== $variant $mode ==="
                & ".\$name.exe" @arguments 2>&1 | Tee-Object "$mode.log"
                $status = $LASTEXITCODE
                Write-Host "Exit: $status"
                if (($variant -eq 'candidate' -and $status -ne 0) -or
                    ($variant -eq 'baseline' -and $status -notin @(0, 1))) {
                    $failed += "$variant $mode ($status)"
                }
            }
        } finally { Pop-Location }
    }
    if ($failed.Count -ne 0) { throw ($failed -join '; ') }
} finally { Pop-Location }
