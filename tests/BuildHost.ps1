. "$PSScriptRoot/../tools/Deps.ps1"
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$src = @('Pairing.cs','Transport.cs','Native.cs','Media.cs') | ForEach-Object { "$repo/windows/client/$_" }
Invoke-Checked "$vs/MSBuild/Current/Bin/Roslyn/csc.exe" /nologo /langversion:latest /platform:x64 /codepage:65001 /r:System.Security.dll "/out:$work/bin/Headless.exe" "$repo/tests/Headless.cs" @src
Invoke-Checked "$work/bin/Headless.exe"
