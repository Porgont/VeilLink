# Source this helper after Deps.ps1. Only the packaged, offline receiver
# is allowed to access WebView2's shared buffers.
$wvVersion='1.0.3719.77'
$wv="$deps/webview2-$wvVersion"
Get-VerifiedFile "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$wvVersion/microsoft.web.webview2.$wvVersion.nupkg" "$wv.zip" '2F6BE3A10A1A8D6D1FDE986AF4131DAB344F8181FFFE75590824E0F4B037ED73'
if(!(Test-Path -LiteralPath "$wv/lib/net462/Microsoft.Web.WebView2.Core.dll")){
    Expand-Archive -LiteralPath "$wv.zip" -DestinationPath $wv -Force
}
$wvRefs=@("/r:$wv/lib/net462/Microsoft.Web.WebView2.Core.dll","/r:$wv/lib/net462/Microsoft.Web.WebView2.WinForms.dll")
function Copy-VeilWebReceiver([string]$target) {
    New-Item -ItemType Directory -Force -Path "$target/Web/vendor" | Out-Null
    Copy-Item -LiteralPath "$wv/lib/net462/Microsoft.Web.WebView2.Core.dll","$wv/lib/net462/Microsoft.Web.WebView2.WinForms.dll","$wv/runtimes/win-x64/native/WebView2Loader.dll" -Destination $target -Force
    foreach($name in @('mark.svg','connect.svg','app.css','peer.js','pair.js','qr.js','pairing-ui.js','vendor/jsQR.js','vendor/jsQR-LICENSE.txt','vendor/qrcode.js','vendor/qrcode-LICENSE.txt')){
        Copy-Item -LiteralPath "$repo/web/$name" -Destination "$target/Web/$name" -Force
    }
    # The receiver, including its WebView2 bridge, is private to the Windows app.
    foreach($name in @('index.html','receiver.css','receiver.js','input.js','desktop.js','pcm.js')){
        Copy-Item -LiteralPath "$repo/windows/receiver/$name" -Destination "$target/Web/$name" -Force
    }
}
