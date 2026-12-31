param([string]$CameraDirectory,[switch]$Pixels)
. "$PSScriptRoot/../tools/Deps.ps1"
if(!$CameraDirectory){$CameraDirectory=Join-Path $work 'bin'}
$CameraDirectory=(Resolve-Path -LiteralPath $CameraDirectory).Path
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$cmake="$vs/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
if(!(Test-Path -LiteralPath $cmake)){$cmake='cmake.exe'}
foreach($arch in @('x64','Win32')){
    $suffix=if($arch -eq 'x64'){''}else{'32'}
    $build=Join-Path $work "native-$arch"
    $cache=(Get-Content "$build/CMakeCache.txt" | Where-Object {$_ -match '^CMAKE_HOME_DIRECTORY:INTERNAL='}) -replace '^CMAKE_HOME_DIRECTORY:INTERNAL=',''
    if(!$cache -or [IO.Path]::GetFullPath($cache) -ne [IO.Path]::GetFullPath("$repo/windows")){throw 'Run tools/Windows.ps1 first.'}
    Invoke-Checked $cmake -S "$repo/windows" -B $build
    Invoke-Checked $cmake --build $build --config Release --target CameraFormats
    Invoke-Checked "$work/bin/CameraFormats$suffix.exe" "$CameraDirectory/VeilCamera$suffix.dll"
    if($Pixels){
        Invoke-Checked $cmake --build $build --config Release --target CameraPixels --parallel 4
        Invoke-Checked python -X utf8 "$repo/tests/camera_pixels.py" "$work/bin/CameraPixels$suffix.exe"
    }
}
