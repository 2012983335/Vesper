param([string]$Exe = "$PSScriptRoot/../build/custom/bin/vesper.exe")
$ErrorActionPreference = 'Stop'
$sandbox = [IO.Path]::GetFullPath("$PSScriptRoot/../build/desktop-auto-exit-test")
$data = Join-Path $sandbox 'ProgramData/Vesper'
New-Item -ItemType Directory -Path $data -Force | Out-Null
foreach ($exitOnDesktop in @($true, $false)) {
    $value = $exitOnDesktop.ToString().ToLowerInvariant()
    "theme = default`ntray = true`ndesktop_auto_exit = $value`n" | Set-Content -LiteralPath "$data/settings.ini" -Encoding utf8
    $tray = Start-Process -FilePath $Exe -ArgumentList @('--sandbox', "`"$sandbox`"", '--tray') -WindowStyle Hidden -PassThru
    try {
        $exited = $tray.WaitForExit(3000)
        if ($exited -ne $exitOnDesktop) { throw "Unexpected tray lifetime with desktop_auto_exit = $value" }
        if ($exited -and $tray.ExitCode -ne 0) { throw "Tray failed with exit code $($tray.ExitCode)" }
        Write-Output "PASS: desktop_auto_exit = $value"
    } finally {
        if (!$tray.HasExited) { Stop-Process -Id $tray.Id }
    }
}
