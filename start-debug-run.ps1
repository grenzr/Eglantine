param([ValidateRange(60,3600)][int]$MaxSeconds = 3600, [switch]$NoHeadset, [switch]$MaxClock,
      [switch]$Nvn, [switch]$KeepWslCache, [string]$ExtraEnv = '',
      [string]$Exe = 'C:\Work\Eglantine-VR\build-msvc-gui-relwithdebinfo\bin\eglantine.exe')
$ErrorActionPreference = 'Stop'
if (Get-Process eglantine -ErrorAction SilentlyContinue) {
    throw 'An emulator is already running; refuse to interrupt it.'
}

$env:EDEN_NX2_DEBUG_SERVER = '127.0.0.1:6545'
$env:EDEN_NX2_DEBUG_WRITE = '1'
$env:EDEN_NX2_HIDE_WINDOW = '1'
$env:EDEN_VR_TEST_MKW_PRESET = '0'
$env:EDEN_VR_GPU_FAST = '1'
$env:EDEN_VR_RESOLUTION_1X = '1'
if ($MaxClock) {
    $env:EDEN_VR_FORCE_MAX_CLOCK = '1'
} else {
    Remove-Item Env:EDEN_VR_FORCE_MAX_CLOCK -ErrorAction SilentlyContinue
}
# -Nvn selects the VTX-HLE graphics path with its own pipeline-cache directory, so test builds do
# not rewrite the profile's caches. Without it the emulated GPU is forced, whatever the profile says.
if ($Nvn) {
    $env:EDEN_NX2_NVN_HLE = '1'
    $env:EDEN_NX2_NVN_CACHE_DIR = 'C:\Work\vr-tests\nvn-cache'
} else {
    $env:EDEN_NX2_NVN_HLE = '0'
    Remove-Item Env:EDEN_NX2_NVN_CACHE_DIR -ErrorAction SilentlyContinue
}
if (!$NoHeadset -and (Test-Path 'C:\Work\vr-on.flag')) {
    $env:EDEN_VR_STEREO = '1'
} else {
    Remove-Item Env:EDEN_VR_STEREO -ErrorAction SilentlyContinue
}
# -ExtraEnv 'NAME=value;NAME2=value2': session-only diagnostics switches for this launch.
foreach ($pair in ($ExtraEnv -split ';' | Where-Object { $_ })) {
    $name, $value = $pair -split '=', 2
    Set-Item -Path "Env:$name" -Value $value
}
# WSL keeps every file it has read in memory it takes from Windows (15-28 GB within minutes of
# heavy use). With the emulator committing about 27 GB that leaves Windows short, which shows as
# stutter and failed allocations. Unless -KeepWslCache is given, a running WSL is asked to drop
# its clean file cache now and once a minute while this emulator runs. Nothing is lost: the
# files are read again from disk when next used. A stopped WSL is left stopped.
$dropWsl = "if (Get-Process vmmemWSL -ErrorAction SilentlyContinue) { wsl.exe -u root -e sh -c 'echo 1 > /proc/sys/vm/drop_caches; echo 1 > /proc/sys/vm/compact_memory' | Out-Null }"
if (!$KeepWslCache) {
    try { Invoke-Expression $dropWsl } catch { Write-Warning "WSL cache drop failed: $_" }
}
# -Exe: another build of the emulator (an A/B against a release binary), run from its own folder.
$p = Start-Process -FilePath $Exe `
    -ArgumentList '-g','"C:\Users\Ryan\Downloads\mkworld 1.0\base\exefs\main"' `
    -WorkingDirectory (Split-Path -Parent $Exe) -PassThru
Set-Content -Path 'C:\Work\vr-run.pid' -Value $p.Id
$started = $p.StartTime.ToUniversalTime().Ticks
$watchdog = "Start-Sleep $MaxSeconds; `$p=Get-Process -Id $($p.Id) -ErrorAction SilentlyContinue; if (`$p -and `$p.StartTime.ToUniversalTime().Ticks -eq $started) { Stop-Process -Id `$p.Id -ErrorAction SilentlyContinue }"
Start-Process powershell -ArgumentList '-NoProfile','-Command',$watchdog -WindowStyle Hidden
if (!$KeepWslCache) {
    $trim = "for (;;) { Start-Sleep 60; `$p=Get-Process -Id $($p.Id) -ErrorAction SilentlyContinue; if (!`$p -or `$p.StartTime.ToUniversalTime().Ticks -ne $started) { break }; $dropWsl }"
    $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($trim))
    Start-Process powershell -ArgumentList '-NoProfile','-EncodedCommand',$encoded -WindowStyle Hidden
}
$p.Id
