# VeilLink

把 Android 手机当作 Windows 的摄像头、麦克风，或同时使用两者。适合已有面捕软件、直播时希望隐藏真人画面的用户。VeilLink 只负责传送音视频。

**[下载 0.1.5 预览版](https://github.com/Porgont/VeilLink/releases/tag/v0.1.5)**　·　[中文上手指南](docs/Quickstart.md)　·　[构建和测试](docs/Development.md)

**Windows 0.1.5** 把「普通模式」和「系统相机」放在同一个主窗口。用 VRChat 时选择「系统相机」，在分辨率和帧率处选「跟随手机」，也可手动设为 720p、1080p、1440p 或 4K。首次使用或升级高清档时按提示安装组件。点「开启系统相机」，在 VRChat 选 **VeilLink (Windows 虚拟摄像头)** 并启用自拍面捕。无需 OBS。手机端沿用 Android 0.1.0，无需重新配对。详见 [升级与 VRChat 设置](docs/Quickstart.md#vrchat-自拍面捕) 和 [完整格式表](docs/Formats.md)。

**直播注意**　Windows 系统相机默认关闭，开启后同一用户下的其他应用也可以读取。请只直播模型画面，勿把任何真人相机加入场景。需要限定读取程序时，使用下方的 DirectShow 设备。设置了程序限制后，系统相机和 OBS 兼容输出都会拒绝开启。

<p>
  <img src="docs/images/desktop.png" alt="Windows 白色接收面板，只显示连接状态、解码信息和左右声道电平" height="423">
  <img src="docs/images/system.png" alt="系统相机模式，在主窗口选择分辨率和帧率" height="423">
  <img src="docs/images/phone.png" alt="手机默认隐藏取景，传输时可以调节倍率、静音和停止" height="423">
</p>

切换到系统相机时，普通 DirectShow 设备会输出黑屏，OBS 兼容工具也会停止。切回普通模式后请手动点「开启普通输出」。两种模式都不显示真人预览。

## 为其他面捕程序限定相机权限

解压 Windows 包，运行 `VeilLink.exe`。选「普通模式」，在「注册相机」里指定实际读取镜头的面捕程序，选「只允许此程序并注册」。配对并开始传输后，若显示「开启普通输出」请先点击，再在面捕软件里选择 **VeilLink Camera**。其他进程通过这个虚拟相机组件读取时会得到黑屏。

电脑端没有打开真人预览的按钮。手机端也默认关闭取景。需要看构图时点「手机取景」，再点「关闭取景」即可停掉本机预览，发给电脑的画面不中断。

- **Ctrl + Shift + F10** 切断并锁定音视频，重启仍保持锁定。**Ctrl + Shift + F11** 静音接收端。也可以用窗口或托盘菜单操作。
- **直播软件只采集模型输出。** 面捕软件自己的预览、桌面捕获或选错视频源依然可能泄露真人画面。开播前遮住镜头，先拿物品做一次本地试录。
- 程序路径限制用于减少误选，无法防御有本机权限的恶意程序。Windows 接收端与 DirectShow 组件通过当前会话内的共享内存交换画面。

<img src="docs/images/camera.png" width="360" alt="注册前选择允许读取相机的程序">

## 能力和要求

| 项目 | 支持范围 |
| --- | --- |
| 手机 | Android 10 起，原生白色界面，支持横竖屏和前台服务。前置、后置分别保存分辨率、帧率、镜像、旋转、倍率、码率。 |
| 视频 | Camera2 与 H.264 编码器共同支持的档位。手机上可实时变焦，在系统开放时可用超广角或独立物理镜头。高速模式和实际帧率受机型、光照、温度与带宽影响。 |
| 连接 | 同一局域网，或 USB 数据线加「USB 网络共享」。可扫码或手输 IPv4 和端口，默认 47382。无需账号和云中转。 |
| Windows | 面向 Windows 11 x64，接收端使用 .NET Framework 和系统 Media Foundation。系统相机支持跟随手机、横竖屏和固定输出。最高 1440p / 120 fps 或 4K / 60 fps，实际帧率受设备和应用限制。另有 32 / 64 位 DirectShow 设备，可按程序限定读取。 |
| 音频 | PCM 16 位，48 / 44.1 kHz。自动优先双声道，必要时回退单声道，也可手动指定。Windows 系统麦克风需另装 [VB-CABLE](https://vb-audio.com/Cable/)，接收端送入 CABLE Input，目标软件选 CABLE Output。 |
| 保护 | 局域网 TLS 配对，断线后相机输出黑屏，意外重连只恢复视频。手机重新开麦需用户确认。电脑版不会自动改用扬声器播放手机音频。 |

<img src="docs/images/landscape.png" width="760" alt="Android 横屏双栏布局，取景关闭时仍可使用变焦滑杆">

截图来自测试环境，`127.0.0.1` 配合本机测试隧道使用。连接实体手机时请选电脑局域网或 USB 网卡的实际地址。图中的网络往返时间不代表摄像头端到端延迟。

## 项目结构

- `android/` 包含手机端原生 Java 应用、相机和录音采集、扫码、传输和本机可选取景。
- `windows/client/` 包含 C# 接收端、托盘、配对和音视频队列。原生解码与音频输出在 `windows/core/`，系统相机在 `windows/system/`，DirectShow 设备在 `windows/filter/`，可选的 OBS 兼容工具在 `windows/bridge/`。
- `tools/` 与 `tests/` 包含构建、打包和回归测试脚本。第三方组件见 [THIRD_PARTY.md](THIRD_PARTY.md)。

测试包括安卓模拟器、合成音视频、Windows 相机服务和 VRChat 自拍面捕。不同手机镜头、USB 网络共享、虚拟音频驱动及其他面捕软件仍需按实际环境验证。
