. "$PSScriptRoot/../tools/Deps.ps1"
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$src=(Get-ChildItem -LiteralPath "$repo/windows/client" -Filter '*.cs').FullName
New-Item -ItemType Directory -Force -Path "$work/check" | Out-Null
Invoke-Checked "$vs/MSBuild/Current/Bin/Roslyn/csc.exe" /nologo /langversion:latest /platform:x64 /codepage:65001 /main:VeilLink.UiCheck /r:System.Drawing.dll /r:System.Windows.Forms.dll /r:System.Security.dll "/win32icon:$repo/artwork/app.ico" "/out:$work/bin/UiCheck.exe" "$repo/tests/UiCheck.cs" @src
Invoke-Checked "$work/bin/UiCheck.exe" "$work/check"
