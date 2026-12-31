# Fresh local credentials for each run. Does not change the installed camera.
param([string]$Emulator, [int]$AdbPort=5037, [switch]$WithDirectShow)
. "$PSScriptRoot/../tools/Deps.ps1"
if ($WithDirectShow -and !$Emulator) { throw 'The relay check requires an emulator.' }
if ($Emulator -and $Emulator -notmatch '^emulator-[0-9]+$') { throw 'Use only a disposable Android emulator.' }
& "$repo/tests/BuildHost.ps1"
$path=Join-Path $work ("tests/loop-"+[Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $path | Out-Null
$proc=Start-Process -FilePath "$work/bin/Headless.exe" -ArgumentList ('"'+$path+'"') -PassThru -WindowStyle Hidden -RedirectStandardOutput "$path/status.txt" -RedirectStandardError "$path/errors.txt"
try {
    for ($n=0; $n -lt 60 -and !(Test-Path -LiteralPath "$path/test.code"); ++$n) {
        if ($proc.HasExited) { throw "An isolated loopback listener could not start. Check port 47382 and $path/errors.txt." }
        Start-Sleep -Milliseconds 150
    }
    Invoke-Checked python -X utf8 -u "$repo/tests/transport_smoke.py" $path
    if ($Emulator) {
        $arguments=@('--case',$path,'--port',"$AdbPort",'--serial',$Emulator)
        Invoke-Checked python -X utf8 -u "$repo/tests/android_smoke.py" @arguments
        if ($WithDirectShow) {
            Invoke-Checked python -X utf8 -u "$repo/tests/relay_smoke.py" @arguments
        }
    }
} finally {
    New-Item -ItemType File -Path "$path/stop" -Force | Out-Null
    if (!$proc.WaitForExit(6000)) { $proc.Kill(); $proc.WaitForExit() }
    $proc.Dispose()
    foreach ($name in @("test.code","pair.dat","request","approve")) {
        $file=Join-Path $path $name
        if(Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file -Force }
    }
    if ($Emulator) {
        $tunnel=& adb -P $AdbPort -s $Emulator reverse --list
        if ($tunnel -match 'tcp:47382 tcp:47382') {
            & adb -P $AdbPort -s $Emulator reverse --remove tcp:47382
        }
    }
    Write-Host "Temporary host stopped. Status log in $path"
}
