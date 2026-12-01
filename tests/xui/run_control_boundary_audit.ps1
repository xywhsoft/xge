param(
    [Parameter(Mandatory = $true)][string]$Dll,
    [string]$ImportLibrary,
    [ValidateSet('statusbar', 'toolbar', 'numeric_input_repeat_stop', 'radio_group_attach_failure', 'scroll_nested_thumb_drag')]
    [string[]]$Test = @('statusbar', 'toolbar', 'numeric_input_repeat_stop', 'radio_group_attach_failure', 'scroll_nested_thumb_drag')
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sourceDll = (Resolve-Path -LiteralPath $Dll).Path
if (-not $ImportLibrary) {
    $ImportLibrary = Join-Path (Split-Path -Parent $sourceDll) 'xge.lib'
}
$library = (Resolve-Path -LiteralPath $ImportLibrary).Path
$runDir = (New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ('xui-control-boundary-' + [guid]::NewGuid().ToString('N')))).FullName
$paths = @((Join-Path $runDir 'xge.dll'))
$failed = $false

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    Copy-Item -LiteralPath $sourceDll -Destination $paths[0]
    Write-Host "Testing $sourceDll (SHA256 $((Get-FileHash -LiteralPath $paths[0]).Hash))"
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $libs = @($library, '-lm', '-lws2_32', '-liphlpapi', '-lgdi32', '-luser32', '-lshell32',
        '-lopengl32', '-lole32', '-lwinmm', '-lavrt')
    foreach ($name in $Test) {
        $stem = "xui_${name}_test"
        $exe = Join-Path $runDir "$stem.exe"
        $paths += $exe
        $sources = @("tests/xui/$stem.c")
        if ($name -ne 'scroll_nested_thumb_drag') { $sources += 'tests/xui/xui_test_proxy.c' }
        & gcc @flags -o $exe @sources @libs
        if ($LASTEXITCODE -ne 0) { throw "$stem compile failed ($LASTEXITCODE)" }
        & $exe
        if ($LASTEXITCODE -ne 0) {
            Write-Host "$stem failed ($LASTEXITCODE)"
            $failed = $true
        }
    }
} finally {
    Pop-Location
    foreach ($path in $paths + $runDir) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
}
exit [int]$failed
