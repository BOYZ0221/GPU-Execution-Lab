# SPDX-FileCopyrightText: 2026 BOYZ0221
# SPDX-License-Identifier: Apache-2.0

param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$Archive
)
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $Archive
$plan = @(
    @{ name = 'etw-240-off-a'; capture = 'off'; count = 240; gate = $false },
    @{ name = 'etw-240-on-a'; capture = 'on'; count = 240; gate = $false },
    @{ name = 'etw-240-on-b'; capture = 'on'; count = 240; gate = $true },
    @{ name = 'etw-240-off-b'; capture = 'off'; count = 240; gate = $true },
    @{ name = 'etw-1200-on'; capture = 'on'; count = 1200; gate = $true },
    @{ name = 'etw-1200-off'; capture = 'off'; count = 1200; gate = $true }
)
$primaryPassed = $false
foreach ($item in $plan) {
    if ($item.gate -and !$primaryPassed) { break }
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $options = @('benchmark','etw','--out',(Join-Path $Archive $item.name),'--adapter','0','--iterations',$item.count,'--capture',$item.capture,'--timeout-ms','60000','--seed','1')
    & $Executable @options *>&1 | Out-File -Encoding utf8 (Join-Path $Archive ($item.name + '.log'))
    $exitCode = $LASTEXITCODE
    $timer.Stop()
    [pscustomobject]@{ name=$item.name; capture=$item.capture; requested=$item.count; exit_code=$exitCode; elapsed_seconds=$timer.Elapsed.TotalSeconds } |
        ConvertTo-Json -Compress | Add-Content -Encoding utf8 (Join-Path $Archive 'ETW_EXECUTIONS.jsonl')
    if ($item.name -eq 'etw-240-on-a') { $primaryPassed = $exitCode -eq 0 }
    if ($exitCode -ne 0 -and $item.gate) { break }
}

