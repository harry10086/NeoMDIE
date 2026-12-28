param(
    [string]$ExePath = "bin\NeoMDIE.exe"
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path $ExePath)) {
    Write-Host "[FAIL] Executable not found: $ExePath"
    exit 1
}

$fullExe = (Resolve-Path $ExePath).Path
$existing = Get-Process -Name "NeoMDIE" -ErrorAction SilentlyContinue
if ($existing) {
    Write-Host "[SKIP] Another NeoMDIE instance is already running (PID: $($existing.Id -join ', ')). Close it first to run standalone smoke test."
    exit 0
}

$tempDir = Join-Path $env:TEMP ("neomdie_smoke_" + [guid]::NewGuid().ToString("N"))
$cjkSub = ([string][char]0x4E2D + [char]0x6587 + " " + [char]0x5B50 + [char]0x76EE + [char]0x5F55)
New-Item -ItemType Directory -Force -Path (Join-Path $tempDir $cjkSub) | Out-Null
1..50 | ForEach-Object {
    Set-Content -Path (Join-Path $tempDir ("file_$_.txt")) -Value "hello $_" -Encoding UTF8
}

$t0 = Get-Date
$proc = Start-Process -FilePath $fullExe -ArgumentList "`"$tempDir`"" -PassThru
try {
    Start-Sleep -Seconds 3
    $proc.Refresh()
    if ($proc.HasExited) {
        Write-Host "[FAIL] NeoMDIE exited prematurely with code $($proc.ExitCode)"
        exit 1
    }
    if (-not $proc.Responding) {
        Write-Host "[FAIL] NeoMDIE is not responding"
        exit 1
    }
    $memMB = [math]::Round($proc.WorkingSet64 / 1MB, 1)
    Write-Host "[PASS] Started cleanly (PID=$($proc.Id), Mem=${memMB}MB, Handles=$($proc.HandleCount), Title='$($proc.MainWindowTitle)')"

    # Trigger file creation/deletion while running to verify watcher stability
    $probeFile = Join-Path $tempDir "live_probe.txt"
    Set-Content -Path $probeFile -Value "probe" -Encoding UTF8
    Start-Sleep -Milliseconds 600
    Remove-Item -Path $probeFile -Force
    Start-Sleep -Milliseconds 800
    $proc.Refresh()
    if ($proc.HasExited -or -not $proc.Responding) {
        Write-Host "[FAIL] NeoMDIE became unstable during directory updates"
        exit 1
    }
    Write-Host "[PASS] Remained responsive during live directory changes"

    # Graceful close
    $closed = $proc.CloseMainWindow()
    if ($closed) {
        if (-not $proc.WaitForExit(5000)) {
            Write-Host "[FAIL] NeoMDIE did not exit within 5s after CloseMainWindow"
            $proc.Kill()
            exit 1
        }
        Write-Host "[PASS] Exited cleanly after CloseMainWindow (ExitCode=$($proc.ExitCode))"
    } else {
        Write-Host "[WARN] CloseMainWindow returned false (possibly close-to-tray enabled); stopping process"
        $proc.Kill()
    }

    $errs = Get-WinEvent -FilterHashtable @{LogName='Application'; Level=2; StartTime=$t0} -ErrorAction SilentlyContinue |
            Where-Object { $_.Message -match 'NeoMDIE' }
    if ($errs) {
        Write-Host "[FAIL] Application crash event(s) detected:"
        $errs | ForEach-Object { Write-Host $_.Message }
        exit 1
    }
    Write-Host "[PASS] Zero Application crash events"
} finally {
    if (-not $proc.HasExited) {
        Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue
    }
    Remove-Item -Path $tempDir -Recurse -Force -ErrorAction SilentlyContinue
}
exit 0
