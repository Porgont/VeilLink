param([string]$Cargo='cargo.exe', [switch]$Test)
. "$PSScriptRoot/Deps.ps1"

$commit='226e91c26e3c8455a0f94515a44fe781af2de152'
$sourceZip="$deps/usbip-audio-$commit.zip"
Get-VerifiedFile "https://codeload.github.com/network-audio/usbip-audio/zip/$commit" $sourceZip '1E5EA837E4F0A66AAB5731B9A81DCDB0F3A38DF11BF5371C01DFD57194CED450'
$sourceParent="$deps/usbip-audio"
$upstream="$sourceParent/usbip-audio-$commit"
if (!(Test-Path -LiteralPath "$upstream/Cargo.toml")) {
    Expand-Archive -LiteralPath $sourceZip -DestinationPath $sourceParent -Force
}
$driver='USBip-0.9.8.1-x64.exe'
Get-VerifiedFile "https://github.com/vadimgrn/usbip-win2/releases/download/v.0.9.8.1/$driver" "$deps/$driver" '38CAD6D4432B52D5BB9409D9AD03B72FDFFC4ADA4CD3A48FBECA1A2752A8518A'
$license="$deps/usbip-win2-LICENSE.txt"
Get-VerifiedFile 'https://raw.githubusercontent.com/vadimgrn/usbip-win2/v.0.9.8.1/LICENSE.txt' $license '723572B1487231EDCC3A2594DA30961C693DA7A0D7B676CA718FE3391920B8CA'

$crate="$work/usb-microphone"
New-Item -ItemType Directory -Force "$crate","$crate/src","$crate/upstream","$work/bin/SystemMicrophone","$work/bin/UsbMicNotices" | Out-Null
Copy-Item -LiteralPath "$repo/windows/mic/usb/Cargo.toml","$repo/windows/mic/usb/Cargo.lock" -Destination $crate -Force
Copy-Item -LiteralPath "$repo/windows/mic/usb/src/lib.rs" -Destination "$crate/src" -Force
Copy-Item -LiteralPath "$upstream/Cargo.toml","$upstream/LICENSE","$upstream/src" -Destination "$crate/upstream" -Recurse -Force
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Visual Studio 2022 with Desktop C++ is required.' }
& "$vs/Common7/Tools/Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Invoke-Checked $Cargo build --release --locked --manifest-path "$crate/Cargo.toml" --target x86_64-pc-windows-msvc
if ($Test) {
    Invoke-Checked $Cargo test --locked --manifest-path "$crate/Cargo.toml" --target x86_64-pc-windows-msvc
}
Copy-Item -LiteralPath "$crate/target/x86_64-pc-windows-msvc/release/veil_usb_mic.dll" -Destination "$work/bin" -Force
Copy-Item -LiteralPath "$deps/$driver" -Destination "$work/bin/SystemMicrophone" -Force
Copy-Item -LiteralPath "$upstream/LICENSE" -Destination "$work/bin/UsbMicNotices/usbip-audio-MIT.txt" -Force
$metadata=& $Cargo metadata --locked --format-version 1 --manifest-path "$crate/Cargo.toml" --filter-platform x86_64-pc-windows-msvc
if($LASTEXITCODE){throw 'Could not identify Rust dependency licenses'}
foreach($package in ($metadata | ConvertFrom-Json).packages) {
    if($package.source -notlike 'registry+*'){continue}
    $packageDir=Split-Path -Parent $package.manifest_path
    foreach($notice in Get-ChildItem -LiteralPath $packageDir -File -Filter 'license*') {
        $target="$work/bin/UsbMicNotices/$($package.name)-$($package.version)-$($notice.Name).txt"
        Copy-Item -LiteralPath $notice.FullName -Destination $target -Force
    }
}
Copy-Item -LiteralPath $license -Destination "$work/bin/UsbMicNotices" -Force
