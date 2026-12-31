param([string]$Version = '0.1.4', [string]$AndroidVersion = '0.1.0')
. "$PSScriptRoot/Deps.ps1"
$bin = Join-Path $work 'bin'
$bundle = Join-Path $work ('package-'+[Guid]::NewGuid().ToString('N'))
$release = Join-Path $work 'release'
New-Item -ItemType Directory -Force -Path $bundle,$release,"$bundle/Notices" | Out-Null
foreach ($file in @('VeilLink.exe','VeilLink-WindowsCamera.msi','VeilLink-OBS.exe','VeilCore.dll','VeilCamera.dll','VeilCamera32.dll')) {
    Copy-Item -LiteralPath "$bin/$file" -Destination $bundle
}
$quick=(Get-Content -Raw -Encoding utf8 "$repo/docs/Quickstart.md") -replace '(?m)^#+ ',''
[IO.File]::WriteAllText("$bundle/Quickstart.txt",$quick.Replace('*','').Replace([char]96,' '),[Text.UTF8Encoding]::new($true))
Copy-Item -Path "$repo/third_party/*.txt" -Destination "$bundle/Notices"
Copy-Item -LiteralPath "$repo/THIRD_PARTY.md" -Destination "$bundle/Notices"
$qr=(Get-Content -Raw "$repo/third_party/qr/qrcodegen.hpp").Split('#')[0]
[IO.File]::WriteAllText("$bundle/Notices/QR-LICENSE.txt",$qr)
$desktop="VeilLink-$Version-Windows-x64.zip"
$mobile="VeilLink-$AndroidVersion-Android.apk"
Compress-Archive -Path "$bundle/*" -DestinationPath "$release/$desktop" -CompressionLevel Optimal -Force
Copy-Item -LiteralPath "$bin/VeilLink.apk" -Destination "$release/$mobile" -Force
$lines=foreach($file in @($desktop,$mobile)){
    $hash=(Get-FileHash -Algorithm SHA256 -LiteralPath "$release/$file").Hash.ToLowerInvariant()
    "$hash  $file"
}
$lines | Set-Content -Encoding ascii -LiteralPath "$release/SHA256SUMS.txt"
Write-Host "Packaged $release"
