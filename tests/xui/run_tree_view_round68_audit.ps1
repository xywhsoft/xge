param(
    [Parameter(Mandatory = $true)][string]$BaselineDllDir,
    [string]$CandidateDllDir,
    [Parameter(Mandatory = $true)][string]$OutputRoot
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$baseline = (Resolve-Path -LiteralPath $BaselineDllDir).Path
$outputParent = (New-Item -ItemType Directory -Path $OutputRoot -Force).FullName
$out = (New-Item -ItemType Directory -Path (Join-Path $outputParent ('focus-' + [guid]::NewGuid().ToString('N')))).FullName
$variants = [ordered]@{ baseline = $baseline }
if ($CandidateDllDir) { $variants['candidate'] = (Resolve-Path -LiteralPath $CandidateDllDir).Path }

$exeName = 'xui_tree_view_round68_adapter_focus_test.exe'
$exe = Join-Path $out $exeName
$tmpDir = (New-Item -ItemType Directory -Path (Join-Path $out 'tmp')).FullName
$oldTemp = @($env:TEMP, $env:TMP, $env:TMPDIR)
$env:TEMP = $env:TMP = $env:TMPDIR = $tmpDir
$cases = @('reorder', 'selection-removed', 'no-selection', 'focus-hidden', 'focus-disabled',
    'focus-removed', 'both-removed')
$expectedBaselineFailures = @('reorder', 'selection-removed', 'no-selection')
$expectedMessage = 'refresh must retain a visible enabled focus ID independently of selection, or fall back to selection'
$failures = @()

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    Write-Host "TreeView audit logs: $out"
    & gcc -O2 -Wall -Wextra -Werror -DXGE_DLL -DXGE_DEBUGMODE=0 '@config/includes.rsp' -o $exe `
        tests/xui/xui_tree_view_round68_adapter_focus_test.c (Join-Path $baseline 'xge.lib')
    if ($LASTEXITCODE -ne 0) { throw "TreeView test compile failed ($LASTEXITCODE)" }
    Write-Host "Shared test EXE SHA256: $((Get-FileHash -LiteralPath $exe).Hash)"
    foreach ($variant in $variants.Keys) {
        $run = (New-Item -ItemType Directory -Path (Join-Path $out $variant)).FullName
        Copy-Item -LiteralPath $exe, (Join-Path $variants[$variant] 'xge.dll') -Destination $run
        Write-Host "[$variant] DLL SHA256: $((Get-FileHash -LiteralPath (Join-Path $run 'xge.dll')).Hash)"
        Push-Location -LiteralPath $run
        try {
            foreach ($case in $cases) {
                $log = Join-Path $run "$case.log"
                & (Join-Path $run $exeName) $case 2>&1 | Tee-Object -FilePath $log
                $status = $LASTEXITCODE
                $expected = $variant -eq 'baseline' -and $case -in $expectedBaselineFailures
                $matched = if ($expected) {
                    $status -eq 1 -and (Get-Content -LiteralPath $log) -ccontains "${case}: $expectedMessage"
                } else { $status -eq 0 }
                Write-Host "[$variant] $case exit=$status"
                if (!$matched) { $failures += "$variant $case ($status)" }
            }
        } finally { Pop-Location }
    }
    if ($failures.Count -ne 0) { throw ($failures -join '; ') }
} finally {
    Pop-Location
    $env:TEMP, $env:TMP, $env:TMPDIR = $oldTemp
}
