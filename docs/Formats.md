# Windows 0.1.4 虚拟摄像头格式

**VRChat 推荐系统相机。** 通过「系统相机」开启 **VeilLink (Windows 虚拟摄像头)**，提供 640 × 480、20 或 30 fps 的 NV12 和 YUY2，横竖屏等比留边。Windows 相机服务可能为接收程序转换格式。系统相机与下方的 DirectShow 首选格式互相独立。

## VeilLink Camera 的 DirectShow 格式

在 Windows 的「设置」→「首选格式」里选择，保存后重开使用摄像头的软件。普通应用的「自动」保留 RGB24、YUY2、NV12 的原有优先顺序。应用明确指定格式时以应用为准。手机发送 H.264，电脑只为每个正在取图的应用转换它实际请求的格式。切换格式不影响配对、音频或预览开关。

当 VRChat.exe 直接打开旧的 VeilLink Camera 时，相机初始只列出 640 × 480、20 fps 的 NV12、I420 和 YUY2，忽略手动首选项。测试环境中，游戏尝试打开这个设备时没有触发组件创建，调整格式仍无法解决。选择名称带「Windows 虚拟摄像头」的设备后，已确认游戏内表情跟随。

可选的 VeilLink-OBS.exe 只发送 640 × 480、20 或 30 fps 的 NV12。OBS Virtual Camera 对应用提供的格式取决于已安装的组件。这个共享输出无法限制到单个应用，使用前请阅读 [隐私提示和启动顺序](Quickstart.md#vrchat-自拍面捕)。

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
