# Third-party notices

* The two source files in third_party/qr are from [Nayuki's QR Code generator](https://github.com/nayuki/QR-Code-generator/tree/9a217d443937f60cc56c1458c39a211d7f2d3af5/cpp) (MIT). The copyright and license are in the source headers.
* [ZXing Core](https://github.com/zxing/zxing/tree/zxing-3.5.4), version 3.5.4, is used for local QR decoding on Android. See third_party/zxing-LICENSE.txt (Apache 2.0).
* [libyuv](https://chromium.googlesource.com/libyuv/libyuv/) is used for pixel conversion and scaling. The build uses the mirror at lemenkov/libyuv, commit 3ec895cdbb7a75273d30347175ded0ff673bf383. See third_party/libyuv-LICENSE.txt and third_party/libyuv-PATENTS.txt.
* The optional VeilLink-OBS tool implements the video queue layout used by [OBS Virtual Camera 32.1.2](https://github.com/obsproject/obs-studio/blob/32.1.2/plugins/win-dshow/shared-memory-queue.c). It requires a separately installed OBS Virtual Camera. The distribution does not include OBS Studio or its camera module.
* The Windows 11 camera is an independent Media Foundation source. See Microsoft's [virtual camera sample](https://github.com/microsoft/Windows-Camera/tree/master/Samples/VirtualCamera) and [Frame Server documentation](https://learn.microsoft.com/en-us/windows-hardware/drivers/stream/frame-server-custom-media-source). The build uses [WiX 5.0.2](https://www.nuget.org/packages/wix/5.0.2) to produce the optional VeilLink installer. WiX is a build tool only.
* No audio driver or third party installer is bundled.
