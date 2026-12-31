$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if (!$env:VEILLINK_WORK) { $env:VEILLINK_WORK = Join-Path $repo '.build' }
$work = [IO.Path]::GetFullPath($env:VEILLINK_WORK)
$deps = Join-Path $work 'deps'
New-Item -ItemType Directory -Force -Path $deps | Out-Null

function Get-VerifiedFile([string]$url, [string]$file, [string]$hash) {
    if (!(Test-Path -LiteralPath $file)) {
        & curl.exe -fLsS --retry 3 --proto '=https' $url -o "$file.part"
        if ($LASTEXITCODE) { throw "Download failed $url" }
        if ((Get-FileHash "$file.part").Hash -ne $hash) { throw "Checksum mismatch $file" }
        Move-Item -LiteralPath "$file.part" -Destination $file
    }
    if ((Get-FileHash -LiteralPath $file).Hash -ne $hash) { throw "Checksum mismatch $file" }
}
function Invoke-Checked([string]$program) {
    & $program @args
    if ($LASTEXITCODE -ne 0) { throw "$program exited with $LASTEXITCODE" }
}
