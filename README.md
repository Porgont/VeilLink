# VeilLink

用手机或另一台电脑提供摄像头和麦克风。VeilLink 负责传输音视频，面捕由你正在使用的软件完成。

**[网页发送](https://cal.pugua.net/veillink/web/#send)　·　[网页接收](https://cal.pugua.net/veillink/web/#receive)　·　[下载 0.2.0 预览版](https://github.com/Porgont/VeilLink/releases/tag/v0.2.0)**

[蒲瓜工具箱](https://cal.pugua.net/tools-veillink.html)　·　[使用指南](docs/Quickstart.md)　·　[开发与测试](docs/Development.md)

## 先选接收方式

| 使用场景 | 从哪里开始 |
| --- | --- |
| 只想在浏览器里接收、查看画面或听声音 | 打开[网页接收](https://cal.pugua.net/veillink/web/#receive)，点「生成配对邀请」。默认隐藏画面、关闭监听。 |
| 安卓、iPhone 或电脑网页发送，给游戏、面捕或会议软件使用 | 运行 Windows 版 `VeilLink.exe`，在首页点「网页接收」。从这里生成邀请，配对后在主窗口设置设备。 |
| 安卓手机需要长期配对、锁屏传输或 USB 网络共享 | 使用 Android 0.1.0 应用，在电脑点「配对手机」。已有用户无需重装 APK。 |

**网页配对**　两台设备连上同一局域网。用发送端扫邀请二维码，或打开[网页发送](https://cal.pugua.net/veillink/web/#send)粘贴邀请。生成回执，带回接收端扫描或粘贴。两边核对码一致后，在发送端选择镜头、麦克风，点「开始发送」。iPhone 用 Safari，无需安装或签名 IPA。手机页面请保持前台。详见[网页说明和连接排查](docs/Quickstart.md#网页收发)。

<img src="docs/images/web.png" width="820" alt="网页接收端的邀请按钮和三步配对说明">

## Windows 0.2.0

首页采用横向布局。左边选相机，右边选麦克风。点击「设置」进入同一窗口内的设置页，保存或返回首页时不打断正在进行的传输。更换输出、注销设备、撤销配对等操作会影响对应功能。

<img src="docs/images/desktop.png" width="880" alt="Windows 横向首页，摄像头与麦克风两栏并排">

- 玩 **VRChat** 建议使用「系统相机」。选择「跟随输入」或 1280 × 720、30 fps，点「开启系统相机」。在游戏里选择 **VeilLink (Windows 虚拟摄像头)**。已安装 0.1.5 系统相机组件无需重装。[VRChat 设置](docs/Quickstart.md#vrchat-自拍面捕)
- 普通面捕、视频通话或需要指定读取程序时，选择「普通模式」，使用 **VeilLink Camera**。[完整格式表](docs/Formats.md)
- 游戏、会议或语音聊天推荐「系统麦克风」。第一次点「安装驱动」，按 Windows 提示确认安装随包的 USB/IP 驱动。点「开启输出」，在 Windows「声音 → 输入」选择 **麦克风 (VeilLink)**。支持 DirectShow 的软件也可注册「普通麦克风」并选择 **VeilLink Microphone**。
- **系统相机手动开启后会持续运行。** 断流时设备保留并输出黑屏，重新收到视频会自动恢复共享。网页断开后需要重新配对并手动发送。要结束共享，请在电脑上点「停止系统相机」或「紧急切断」。

**直播注意**　系统相机默认关闭，开启后同一用户下的其他应用也可能读取。请只直播模型画面，勿把真人相机加入场景。设置程序限制后只能使用普通相机，系统相机和 OBS 兼容输出都会拒绝开启。切换到系统相机时普通设备输出黑屏，切回普通模式需要再次点击「开启普通输出」。

<details>
<summary>查看系统相机与设置页</summary>
<img src="docs/images/system.png" width="860" alt="系统相机模式与分辨率、帧率选项">
<img src="docs/images/options.png" width="860" alt="在主窗口内设置格式、音频和隐私">
</details>

## 为其他面捕程序限定相机权限

解压 Windows 包，运行 `VeilLink.exe`。选「普通模式」，在「注册相机」里指定实际读取镜头的面捕程序，选「只允许此程序并注册」。配对并开始传输后，若显示「开启普通输出」请先点击，再在面捕软件里选择 **VeilLink Camera**。其他进程通过这个虚拟相机组件读取时会得到黑屏。

Windows 客户端没有真人预览按钮。纯网页预览需要二次确认，安卓应用默认关闭取景。需要看构图时点「手机取景」，再点「关闭取景」即可停掉本机预览，发给电脑的画面不中断。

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
| Windows | 面向 Windows 11 x64，接收端使用 .NET Framework 和系统 Media Foundation。系统相机支持跟随输入、横竖屏和固定输出。最高 1440p / 120 fps 或 4K / 60 fps，实际帧率受设备和应用限制。另有 32 / 64 位 DirectShow 设备，可按程序限定读取。 |
| 音频 | Windows 0.2.0 可在首页选择「普通麦克风」或「系统麦克风」并查看用法。普通模式供 DirectShow 应用使用，系统模式可在 Windows「声音 → 输入」选择 VeilLink。首次安装系统驱动需管理员批准。已安装的 VB-CABLE 仍可在设置里选择。|
| 网页 | HTTPS 页面通过 WebRTC 直连，双方通过扫码或复制交换一次性配对信息。无需账号、配对服务器或媒体中继。Windows 客户端的网页接收功能使用 WebView2 运行时。 |
| 保护 | 安卓应用通过局域网 TLS 配对，断线后相机输出黑屏，意外重连只恢复视频。手机重新开麦需用户确认。电脑版不会自动改用扬声器播放手机音频。 |

<img src="docs/images/landscape.png" width="760" alt="Android 横屏双栏布局，取景关闭时仍可使用变焦滑杆">

截图来自测试环境，`127.0.0.1` 配合本机测试隧道使用。连接实体手机时请选电脑局域网或 USB 网卡的实际地址。图中的网络往返时间不代表摄像头端到端延迟。

## 项目结构

- `web/` 是工具箱的静态收发页面，也随 Windows 包一起分发。无需网站构建步骤。
- `android/` 包含手机端原生 Java 应用、相机和录音采集、扫码、传输和本机可选取景。
- `windows/client/` 包含 C# 接收端、托盘、配对和音视频队列。原生解码与音频输出在 `windows/core/`，系统相机在 `windows/system/`，DirectShow 设备在 `windows/filter/`，USB/IP 麦克风在 `windows/mic/usb/`，可选的 OBS 兼容工具在 `windows/bridge/`。
- `tools/` 与 `tests/` 包含构建、打包和回归测试脚本。第三方组件见 [THIRD_PARTY.md](THIRD_PARTY.md)。

新版网页验证使用安卓模拟器、Windows 浏览器和合成音视频。已测试 Windows 客户端的隔离接收路径。iPhone 实机、不同手机镜头和实际游戏表现仍需在对应环境验证。
