# Build the optional Frame Server source installer. Does not install it.
param([string]$Destination)
. "$PSScriptRoot/Deps.ps1"
$src="$work/bin/VeilLinkSource.dll"
if(!(Test-Path -LiteralPath $src)){throw 'Build the x64 native targets first.'}
if(!$Destination){$Destination="$work/bin/VeilLink-WindowsCamera.msi"}
$sha='F30EF0C74E2A986126539C5780BE93AC24E8136EAF723B1937B26272703AE173'
$pkg="$deps/wix.5.0.2.nupkg"
Get-VerifiedFile 'https://api.nuget.org/v3-flatcontainer/wix/5.0.2/wix.5.0.2.nupkg' $pkg $sha
if((Get-FileHash -LiteralPath $pkg).Hash -ne $sha){throw 'WiX package checksum mismatch'}
$wix="$deps/wix.5.0.2/tools/net6.0/any/wix.dll"
if(!(Test-Path -LiteralPath $wix)){
    [IO.Compression.ZipFile]::ExtractToDirectory($pkg,"$deps/wix.5.0.2",$true)
}
$dotnet=(Get-Command dotnet.exe -CommandType Application -ErrorAction Stop).Source
Invoke-Checked $dotnet --roll-forward Major $wix build -arch x64 -d "SourcePath=$src" -out $Destination -pdbtype none "$repo/windows/system/camera.wxs"
Write-Host "Built $Destination"
