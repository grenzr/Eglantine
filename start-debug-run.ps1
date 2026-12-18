param([ValidateRange(60,3600)][int]$MaxSeconds = 3600, [switch]$NoHeadset, [switch]$MaxClock)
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
if (!$NoHeadset -and (Test-Path 'C:\Work\vr-on.flag')) {
    $env:EDEN_VR_STEREO = '1'
} else {
    Remove-Item Env:EDEN_VR_STEREO -ErrorAction SilentlyContinue
}
$p = Start-Process -FilePath 'C:\Work\Eglantine-VR\build-msvc-gui-relwithdebinfo\bin\eglantine.exe' `
    -ArgumentList '-g','"C:\Users\Ryan\Downloads\mkworld 1.0\base\exefs\main"' `
    -WorkingDirectory 'C:\Work\Eglantine-VR\build-msvc-gui-relwithdebinfo\bin' -PassThru
Set-Content -Path 'C:\Work\vr-run.pid' -Value $p.Id
$started = $p.StartTime.ToUniversalTime().Ticks
$watchdog = "Start-Sleep $MaxSeconds; `$p=Get-Process -Id $($p.Id) -ErrorAction SilentlyContinue; if (`$p -and `$p.StartTime.ToUniversalTime().Ticks -eq $started) { Stop-Process -Id `$p.Id -ErrorAction SilentlyContinue }"
Start-Process powershell -ArgumentList '-NoProfile','-Command',$watchdog -WindowStyle Hidden
$p.Id
