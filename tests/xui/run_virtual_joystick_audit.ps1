[CmdletBinding()]
param(
    [ValidatePattern('^[0-9a-fA-F]{7,40}$')]
    [string]$Baseline = '056e30ba',
    [switch]$Benchmark,
    [switch]$NativeSmoke
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$control = 'src/xui/controls/xui_virtual_joystick.c'
$test = 'tests/xui/xui_virtual_joystick_test.c'
$cc = if ($env:CC) { $env:CC } else { 'gcc' }

function Invoke-Checked {
    param([string]$Command, [string[]]$Arguments)
    & $Command @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Command failed (exit $LASTEXITCODE)" }
}

Push-Location $repo
try {
    $revision = git rev-parse --verify "$Baseline^{commit}"
    if ($LASTEXITCODE -ne 0) { throw "Invalid baseline: $Baseline" }
    $audit = Join-Path $repo ('build/virtual-joystick-audit-' + $revision.Substring(0, 8))
    $snapshot = Join-Path $audit 'source'
    $before = Join-Path $audit 'before'
    $after = Join-Path $audit 'after'
    $archive = Join-Path $audit 'baseline.tar'
    $out = 'build/joystick'
    $runtime = Join-Path $snapshot $out
    $exe = 'xui_virtual_joystick_test.exe'
    $smoke = 'xui_virtual_joystick.exe'
    New-Item -ItemType Directory -Path $snapshot, $before, $after -Force | Out-Null
    Invoke-Checked git @('archive', '--format=tar', '-o', $archive, $revision)
    Invoke-Checked tar @('-xf', $archive, '-C', $snapshot)

    Push-Location $snapshot
    try {
        Invoke-Checked python @('tools/build/build.py', 'default', $out)
        $flags = @('-O2', '-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-unused-function',
            '-Wno-cast-function-type', '-DXGE_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
        $libs = @((Join-Path $runtime 'xge.lib'), '-lm', '-lws2_32', '-liphlpapi', '-lgdi32',
            '-luser32', '-lshell32', '-lopengl32', '-lole32', '-lwinmm', '-lavrt')
        Invoke-Checked $cc ($flags + @('-o', (Join-Path $before $exe), (Join-Path $repo $test),
            'tests/xui/xui_test_proxy.c') + $libs)
        Copy-Item -LiteralPath (Join-Path $before $exe) -Destination $after
        if ($NativeSmoke) {
            Invoke-Checked $cc ($flags + @('-o', (Join-Path $before $smoke),
                'examples/xui/xui_virtual_joystick/main.c') + $libs)
            Copy-Item -LiteralPath (Join-Path $before $smoke) -Destination $after
        }
        Copy-Item -Path (Join-Path $runtime '*.dll') -Exclude '*.unstripped.dll' -Destination $before
        Copy-Item -LiteralPath (Join-Path $repo $control) -Destination (Join-Path $snapshot $control)
        Invoke-Checked python @('tools/build/build.py', 'default', $out)
        $report = Get-Content -Raw (Join-Path $runtime 'build-report.json') | ConvertFrom-Json
        Write-Host ('Candidate compiled: ' + ($report.compiled -join ', '))
        Copy-Item -Path (Join-Path $runtime '*.dll') -Exclude '*.unstripped.dll' -Destination $after

        foreach ($dir in @($before, $after)) {
            Write-Host "Testing $dir"
            Get-FileHash -LiteralPath (Join-Path $dir $exe), (Join-Path $dir 'xge.dll') |
                ForEach-Object { Write-Host "$($_.Hash) $($_.Path)" }
            & (Join-Path $dir $exe)
            $result = $LASTEXITCODE
            Write-Host "Functional test exit: $result"
            if ($dir -eq $after -and $result -ne 0) { throw 'Candidate functional test failed' }
            if ($Benchmark) { Invoke-Checked (Join-Path $dir $exe) @('--bench') }
            if ($NativeSmoke) { Invoke-Checked (Join-Path $dir $smoke) @('--frames', '5') }
        }
    } finally {
        Pop-Location
    }
} finally {
    Pop-Location
}
