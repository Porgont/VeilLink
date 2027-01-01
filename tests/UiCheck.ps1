. "$PSScriptRoot/../tools/Deps.ps1"
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$cmake="$vs/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
if(!(Test-Path -LiteralPath $cmake)){$cmake='cmake.exe'}
$build=Join-Path $work 'native-x64'
Invoke-Checked $cmake -S "$repo/windows" -B $build
Invoke-Checked $cmake --build $build --config Release --target UiTestCore VeilCamera --parallel 4
. "$PSScriptRoot/../tools/WebReceiver.ps1"
$isolated=Join-Path $work 'bin/ui-test'
Copy-VeilWebReceiver $isolated
Copy-Item -LiteralPath "$work/bin/VeilCamera.dll" -Destination $isolated -Force
$src=(Get-ChildItem -LiteralPath "$repo/windows/client" -Filter '*.cs').FullName
New-Item -ItemType Directory -Force -Path "$work/check" | Out-Null
Invoke-Checked "$vs/MSBuild/Current/Bin/Roslyn/csc.exe" /nologo /langversion:latest /platform:x64 /codepage:65001 /main:VeilLink.UiCheck /r:System.Drawing.dll /r:System.Windows.Forms.dll /r:System.Security.dll "/win32icon:$repo/artwork/app.ico" "/out:$isolated/UiCheck.exe" "$repo/tests/UiCheck.cs" @wvRefs @src
Invoke-Checked "$isolated/UiCheck.exe" "$work/check"
