# Run tests/UiCheck.ps1 first to build the private media bus.
. "$PSScriptRoot/../tools/Deps.ps1"
. "$PSScriptRoot/../tools/WebReceiver.ps1"
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$test="$work/bin/ui-test"
Copy-VeilWebReceiver $test
$src=(Get-ChildItem -LiteralPath "$repo/windows/client" -Filter '*.cs').FullName
Invoke-Checked "$vs/MSBuild/Current/Bin/Roslyn/csc.exe" /nologo /langversion:latest /platform:x64 /codepage:65001 /main:VeilLink.WebBridgeTest /r:System.Drawing.dll /r:System.Windows.Forms.dll /r:System.Security.dll "/win32icon:$repo/artwork/app.ico" "/out:$test/WebCheck.exe" "$repo/tests/WebBridge.cs" @wvRefs @src
Invoke-Checked node "$repo/tests/WebBridge.cjs" "$test/WebCheck.exe" "$work/check"
