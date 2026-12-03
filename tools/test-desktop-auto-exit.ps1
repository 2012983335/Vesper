param([string]$Exe = "$PSScriptRoot/../build/custom/bin/vesper.exe")
$ErrorActionPreference = 'Stop'
$sandbox = [IO.Path]::GetFullPath("$PSScriptRoot/../build/desktop-auto-exit-test")
$data = Join-Path $sandbox 'ProgramData/Vesper'
New-Item -ItemType Directory -Path $data -Force | Out-Null
foreach ($case in @(
    @{ AutoExit = $true; Startup = $false; TrayEnabled = $true; Exits = $false },
    @{ AutoExit = $true; Startup = $true; TrayEnabled = $true; Exits = $true },
    @{ AutoExit = $true; Startup = $false; TrayEnabled = $true; Exits = $false },
    @{ AutoExit = $false; Startup = $true; TrayEnabled = $true; Exits = $false },
    @{ AutoExit = $false; Startup = $false; TrayEnabled = $false; Exits = $true }
)) {
    $value = $case.AutoExit.ToString().ToLowerInvariant()
    $enabled = $case.TrayEnabled.ToString().ToLowerInvariant()
    "theme = default`ntray = $enabled`ndesktop_auto_exit = $value`n" | Set-Content -LiteralPath "$data/settings.ini" -Encoding utf8
    $arguments = @('--sandbox', "`"$sandbox`"", '--tray')
    if ($case.Startup) { $arguments += '--startup' }
    $tray = Start-Process -FilePath $Exe -ArgumentList $arguments -WindowStyle Hidden -PassThru
    try {
        $exited = $tray.WaitForExit(3000)
        if ($exited -ne $case.Exits) { throw "Unexpected tray lifetime: desktop_auto_exit=$value startup=$($case.Startup) tray=$enabled" }
        if ($exited -and $tray.ExitCode -ne 0) { throw "Tray failed with exit code $($tray.ExitCode)" }
        Write-Output "PASS: desktop_auto_exit=$value startup=$($case.Startup) tray=$enabled"
    } finally {
        if (!$tray.HasExited) { Stop-Process -Id $tray.Id }
    }
}

# A manual window launch must also start its own tray, even after startup exited.
"theme = default`ntray = true`ndesktop_auto_exit = true`n" | Set-Content -LiteralPath "$data/settings.ini" -Encoding utf8
$app = Start-Process -FilePath $Exe -ArgumentList @('--sandbox', "`"$sandbox`"", '--show', 'library') -WindowStyle Hidden -PassThru
$children = @()
try {
    if ($app.WaitForExit(3000)) { throw 'Manual app launch unexpectedly exited' }
    $children = @(Get-CimInstance Win32_Process | Where-Object {
        $_.ParentProcessId -eq $app.Id -and $_.Name -eq 'vesper.exe' -and
        $_.CommandLine.Contains($sandbox) -and $_.CommandLine.Contains('--tray')
    })
    if ($children.Count -ne 1) { throw 'Manual app launch did not restore its tray' }
    $trayProcess = Get-Process -Id $children[0].ProcessId
    if ($trayProcess.WaitForExit(1000)) { throw 'Restored tray unexpectedly exited' }
    Write-Output 'PASS: manual window launch restores the tray while desktop_auto_exit remains true'
} finally {
    foreach ($child in $children) { Stop-Process -Id $child.ProcessId -ErrorAction SilentlyContinue }
    if (!$app.HasExited) { Stop-Process -Id $app.Id }
}
