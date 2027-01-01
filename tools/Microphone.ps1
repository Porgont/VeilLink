param([Parameter(Mandatory=$true)][string]$Wdk)
. "$PSScriptRoot/Deps.ps1"
# Microsoft.Windows.WDK.x64 10.0.26100.6584, extracted c/ directory.
$version='10.0.26100.0'
$sdk=[Environment]::GetFolderPath('ProgramFilesX86')+'/Windows Kits/10'
$vswhere=[Environment]::GetFolderPath('ProgramFilesX86')+'/Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vc=(Get-Content "$vs/VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt" -Raw).Trim()
$bin="$vs/VC/Tools/MSVC/$vc/bin/Hostx64/x64"
$km="$Wdk/Include/$version/km"
$src="$repo/windows/mic/driver"
$out=Join-Path $work 'unsigned-mic'
New-Item -ItemType Directory -Force $out | Out-Null
Invoke-Checked "$bin/cl.exe" /nologo /c /kernel /Zl /GS /GR- /W4 /O2 /std:c++17 /utf-8 /D_AMD64_ /DAMD64 /D_WIN64 /DNTDDI_VERSION=0x0A00000B /D_WIN32_WINNT=0x0A00 "/I$km" "/I$km/crt" "/I$sdk/Include/$version/shared" "/I$sdk/Include/$version/um" "/Fo$work/VeilMic.obj" "$src/microphone.cpp"
Invoke-Checked "$bin/link.exe" /nologo /driver /subsystem:native /nodefaultlib /entry:GsDriverEntry /MACHINE:X64 /dynamicbase /nxcompat /integritycheck "/LIBPATH:$Wdk/Lib/$version/km/x64" ntoskrnl.lib hal.lib portcls.lib ks.lib ksguid.lib bufferoverflowfastfailk.lib "$work/VeilMic.obj" "/out:$out/VeilMic.sys"
Copy-Item "$src/VeilMic.inf" $out -Force
Invoke-Checked "$Wdk/tools/$version/x64/infverif.exe" /w "$out/VeilMic.inf"
Invoke-Checked "$Wdk/bin/$version/x86/Inf2Cat.exe" "/driver:$out" '/os:10_CO_X64,10_NI_X64,10_GE_X64'
$ddf="$work/VeilMic.ddf"
@"
.Set CabinetNameTemplate=VeilMic-submission.cab
.Set DiskDirectoryTemplate="$work"
.Set Cabinet=on
.Set Compress=on
.Set CompressionType=MSZIP
.Set RptFileName="$work\VeilMic-cab.rpt"
.Set InfFileName="$work\VeilMic-cab.inf"
.Set DestinationDir=VeilMic
"$out\VeilMic.inf"
"$out\VeilMic.sys"
"$out\VeilMic.cat"
"@ | Set-Content -LiteralPath $ddf -Encoding ascii
Invoke-Checked 'makecab.exe' /f $ddf
Write-Host "Unsigned driver and CAB for Microsoft signing: $work"
