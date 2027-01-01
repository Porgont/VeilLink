param([switch]$OnlyDependencies, [switch]$ClientOnly)
. "$PSScriptRoot/Deps.ps1"
$commit = '3ec895cdbb7a75273d30347175ded0ff673bf383'
Get-VerifiedFile "https://codeload.github.com/lemenkov/libyuv/zip/$commit" "$deps/yuv.zip" 'C7B7EFF4601F7578A8EC61258EBDBCBDFC96DA9CFC18EEEC8F785F565F70E239'
$yuv = "$deps/libyuv/libyuv-$commit"
if (!(Test-Path -LiteralPath "$yuv/CMakeLists.txt")) { Expand-Archive "$deps/yuv.zip" "$deps/libyuv" -Force }
$bin = "$work/bin"
New-Item -ItemType Directory -Force -Path $bin | Out-Null
$vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Visual Studio 2022 with Desktop C++ is required.' }
$cmake = "$vs/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
if (!(Test-Path $cmake)) { $cmake = 'cmake.exe' }
if (!$ClientOnly) {
    foreach ($arch in @('x64', 'Win32')) {
        $out = "$work/native-$arch"
        Invoke-Checked $cmake -S "$repo/windows" -B $out -G 'Visual Studio 17 2022' -A $arch "-DYUV_DIR=$yuv" "-DBIN_DIR=$bin"
        $target = if ($OnlyDependencies) { 'yuv' } else { 'ALL_BUILD' }
        Invoke-Checked $cmake --build $out --config Release --target $target --parallel 4
    }
}
if (!$ClientOnly -and !$OnlyDependencies) {
    & "$PSScriptRoot/SystemCamera.ps1"
    & "$PSScriptRoot/UsbMicrophone.ps1"
}
if (!$OnlyDependencies) {
    . "$PSScriptRoot/WebReceiver.ps1"
    Copy-VeilWebReceiver $bin
    $csc = "$vs/MSBuild/Current/Bin/Roslyn/csc.exe"
    $src = (Get-ChildItem -LiteralPath "$repo/windows/client" -Filter '*.cs').FullName
    Invoke-Checked $csc /nologo /langversion:latest /target:winexe /platform:x64 /optimize+ /utf8output /codepage:65001 /deterministic /r:System.dll /r:System.Core.dll /r:System.Security.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll "/win32manifest:$repo/windows/client/app.manifest" "/win32icon:$repo/artwork/app.ico" "/out:$bin/VeilLink.exe" @wvRefs @src
    Write-Host "Built $bin/VeilLink.exe"
}
