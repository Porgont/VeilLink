# Windows 0.2.0 虚拟摄像头格式

## 系统相机

**VRChat 推荐选择 VeilLink (Windows 虚拟摄像头)**。主窗口选「系统相机」后可直接调整输出分辨率和帧率。每次开启使用一组固定规格，提供 NV12 和 YUY2，Windows 相机服务可能为应用转换格式。下方普通模式的首选格式不影响系统相机。

| 选项 | 范围 |
| --- | --- |
| 跟随输入 | 分辨率、帧率可分别跟随。取开启瞬间的解码宽高和手机采集档位，受输出上限约束。|
| 4∶3 横屏 | 640 × 480、800 × 600、960 × 720、1280 × 960、1440 × 1080 |
| 16∶9 横屏 | 960 × 540、1280 × 720、1920 × 1080、2560 × 1440、3840 × 2160 |
| 竖屏 | 480 × 640、720 × 1280、1080 × 1920、1440 × 2560、2160 × 3840 |
| 固定帧率 | 15、20、24、25、30、48、50、60、90、120 fps。像素总数超过 2560 × 1440 时最高 60 fps。|

转动手机时按原比例留边，不裁切。要改输出规格，请先停止再开启系统相机，必要时在接收程序里重选设备。高帧率或高分辨率需要手机、网络、电脑和目标软件共同支持。输入 30 fps 时，输出 60 fps 只会重复画面。选择高于输入的分辨率也无法补回原本没有的细节。想降低游戏负载时，建议使用 640 × 480 或 1280 × 720、30 fps。

## VeilLink Camera 的 DirectShow 格式

在 Windows 的「设置」→「普通模式首选格式」里选择，保存后重开使用摄像头的软件。普通应用的「自动」保留 RGB24、YUY2、NV12 的原有优先顺序。应用明确指定格式时以应用为准。安卓应用发送 H.264，网页通过 WebRTC 协商，电脑只为每个正在取图的应用转换它实际请求的格式。切换格式不影响配对、音频或预览开关。

当 VRChat.exe 直接打开旧的 VeilLink Camera 时，相机初始只列出 640 × 480、20 fps 的 NV12、I420 和 YUY2，忽略手动首选项。测试环境中，游戏尝试打开这个设备时没有触发组件创建，调整格式仍无法解决。选择名称带「Windows 虚拟摄像头」的设备后，已确认游戏内表情跟随。

普通模式下可选的 VeilLink-OBS.exe 只发送 640 × 480、20 或 30 fps 的 NV12。OBS Virtual Camera 对应用提供的格式取决于已安装的组件。这个共享输出无法限制到单个应用，使用前请阅读 [隐私提示和启动顺序](Quickstart.md#vrchat-自拍面捕)。

| 类别 | 可选的 DirectShow 子类型 |
| --- | --- |
| 半平面 YUV | NV12、NV21、NV16、NV61、NV24、NV42、NV11 |
| 平面 YUV | I420、IYUV、YV12、I422、YV16、I444、YV24、YVU9 |
| 打包 YUV | YUY2、YUYV、UYVY、YVYU、VYUY、AYUV、HDYC、Y411、Y41P、Y211、Y41T、Y42T、v308、v408 |
| 高位深 YUV | P010、P016、P210、P216、P410、P416、Y210、Y216、Y410、Y416、v210、v216、v410 |
| RGB | RGB24、RGB32、ARGB32、RGB565、RGB555、ARGB1555、ARGB4444、A2R10G10B10、A2B10G10R10、RGB8、RGB4、RGB1 |
| 灰度 | Y800、GREY、Y8、Y16 |
| 压缩 | MJPEG（MJPG）、H.264（H264）、HEVC、VP8（VP80）、VP9（VP90） |

应用还可显式请求 YU12、I400、Y42B、Y444、YUNV、UYNV、Y422、2vuy、h264、x264、X264、H265、h265、hevc。它们沿用已有的像素排列或码流。某些子类型对齐要求不同，具体尺寸以协商结果为准。

- 手机解码后的中间帧为 8 位 I420。高位深格式用于接口兼容，无法恢复原始精度或 HDR。只输出已完成方向和镜像处理的画面。
- MJPEG 通过 Windows WIC 编码。其余压缩格式取决于相应位数的系统同步编码器，最高开放 3840 × 2160 或等面积竖屏、60 fps，实际性能受设备和负载影响。建议面捕优先用未压缩格式。
- 压缩帧独立解码。未连接、锁定、读取进程不匹配或画面过期时送出黑帧，清零可复用缓冲区内剩余的图像数据。第三方软件可能缓存画面。
- 在测试电脑上，两种位数分别验证了简化档位的三种格式，并各通过 89 组常规采集测试，含 63 个列出名称、14 个别名、12 组负高度 RGB。使用红、绿、蓝、白合成色块检查颜色、方向和黑帧，压缩输出由 FFmpeg 独立解码。
- 本机 FFmpeg 的 DirectShow 输入能直接选用 NV12、NV21、YUY2、MJPEG、H.264、VP8 和 VP9。NV16、NV24、HEVC 在测试接收引脚能正常取帧，本机 FFmpeg 的 DirectShow 输入未能直接选用。遇到类似情况可改回自动或 NV12。
- Unity 2022.3.22f1 独立测试中，自动、NV12、MJPEG、HEVC 四种首选项下的七档 WebCamTexture 请求均成功，Unity 最终请求了 YUY2。该测试只验证 Unity 采集行为。

像素布局参考 Microsoft 的 [DirectShow YUV](https://learn.microsoft.com/en-us/windows/win32/directshow/yuv-video-subtypes)、[RGB](https://learn.microsoft.com/en-us/windows/win32/directshow/uncompressed-rgb-video-subtypes)、[高位深 YUV](https://learn.microsoft.com/en-us/windows/win32/medfound/10-bit-and-16-bit-yuv-video-formats) 及 Apple 的 [TN2162](https://developer.apple.com/library/archive/technotes/tn2162/_index.html)。
