# Opt-in test. Requires no existing VeilLink camera registration.
. "$PSScriptRoot/../tools/Deps.ps1"
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$src=(Get-ChildItem -LiteralPath "$repo/windows/client" -Filter '*.cs').FullName
foreach($arch in @('x64','x86')) {
    $test=if($arch -eq 'x86'){'Registration32'}else{'Registration'}
    Invoke-Checked "$vs/MSBuild/Current/Bin/Roslyn/csc.exe" /nologo /langversion:latest "/platform:$arch" /codepage:65001 /main:VeilLink.Registration /r:System.Drawing.dll /r:System.Windows.Forms.dll /r:System.Security.dll "/out:$work/bin/$test.exe" "$repo/tests/Registration.cs" @src
}
Invoke-Checked "$work/bin/Registration.exe"
