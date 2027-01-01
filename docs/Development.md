# 构建和验证

VeilLink Windows 0.2.1 和 Android 0.1.0 面向 Android 10 及以上版本与 Windows 11 x64。以下命令在 Windows 的 PowerShell 7 中从仓库根目录运行。首次构建需要联网获取带固定校验值的 ZXing、libyuv、WiX、WebView2 SDK 及 USB/IP 相关依赖。日常运行无需这些下载源。

## 构建

Windows 端使用 Visual Studio 2022 的「使用 C++ 的桌面开发」组件、x64 / x86 MSVC、Windows SDK、MSBuild Roslyn 编译器和 CMake。测试使用 MSVC 19.44、Windows SDK 10.0.26100 和系统 .NET Framework 4.8 系列。完整构建另需 Rust 1.88 或更高版本（x86_64-pc-windows-msvc）及 .NET SDK 8，构建脚本会下载并校验 WiX 5.0.2。编译和打包都不会自动安装系统相机。使用发布包无需编译工具或 FFmpeg。

Android 端设置 `JAVA_HOME` 指向 JDK 17 或以上版本，`ANDROID_HOME` 指向 Android SDK。安装 `platforms;android-36` 和 `build-tools;36.0.0`。测试使用 JDK 26。APK 最低 API 29，目标 API 36。

```powershell
./tools/Windows.ps1
./tools/Android.ps1
./tools/Package.ps1
```

默认写入仓库的 `.build/bin` 和 `.build/release`。如需在其他位置构建，提前把环境变量 `VEILLINK_WORK` 设为一个独立的绝对路径。仅改 Windows 界面时，已有原生构建的前提下可用 `./tools/Windows.ps1 -ClientOnly`。

`Android.ps1` 默认生成本机开发密钥。开发版无法覆盖不同签名的安装包。正式签名时，在独立的构建进程中提供 `VEILLINK_KEY_PASSWORD`，使用 `./tools/Android.ps1 -Release -SigningKey <本地密钥路径> -Alias veillink`。私钥与口令不得提交或写入日志。发布更新时保持相同签名并递增 AndroidManifest.xml 内的 versionCode。Windows 预览包未做 Authenticode 签名。

## 网页和 Windows 接收

`web/` 可以直接部署到 HTTPS 站点的子目录下。本机开发可用 `python -m http.server 8080 --bind 127.0.0.1 --directory web` 启动，查看发送页，手机访问需要有效 HTTPS。公开站点只部署 `web/`，请勿将 `windows/receiver/` 发布到站点。接收页和原生桥接代码只存在于 Windows 客户端。构建时 `tools/WebReceiver.ps1` 从 `web/` 复制共享的配对、传输、样式和二维码模块，再复制 `windows/receiver/` 的离线页面及 WebView2 绑定。客户端无需架设网页服务器。

邀请和回执先协商数据通道，包含单次标识和连接参数。邀请使用网址片段，加载后移除。只传递本地 UDP 主机候选地址或 mDNS 名称，不配置 STUN 或 TURN 服务器。浏览器不公开发送端地址时仍可向邀请端发起连接。点击「开始发送」才请求媒体并通过数据通道协商视频和音频。核对码来自两端的 DTLS 指纹，请在自己的设备间比对。扫码需要单独的镜头授权。

Windows 客户端只允许包内接收页使用共享缓冲区。视频按最新帧读取，优先传递 I420 或 NV12，必要时使用受限尺寸的 RGBA 回退。AudioWorklet 每 10 毫秒提供一块 48 kHz PCM。相机和麦克风共用原生应用的输出逻辑。网页发送者和安卓应用互斥，断开清除缓冲，锁定后拒绝新媒体。Windows 客户端内置接收页没有预览、监听或发送入口。

### 网页测试

使用 Node.js 和 Playwright。在独立目录安装 Playwright 后将 NODE_PATH 设为其 node_modules，按需安装浏览器。测试使用模拟输入和本地 HTTP 回环。WebBridge 需要 Windows 11 x64、WebView2 运行时、Edge 和已构建的 Windows 组件，不会注册系统设备。

```powershell
node tests/WebCheck.cjs edge edge all
node tests/WebCheck.cjs edge firefox all
node tests/WebCheck.cjs firefox edge all
node tests/WebCheck.cjs webkit webkit layout
./tests/WebBridge.ps1
```

WebCheck 的前两个参数指定模拟 Windows 接收面板和网页发送端的浏览器引擎，第三个参数选择测试范围。测试单独加载离线接收页面并模拟原生接口。WebBridge 另用 WebView2 和隔离的媒体通道验证 Windows 端。可设置 VEILLINK_WEB_CHECK 保存截图，其中的配对信息请勿发布。测试地址由 VEILLINK_WEB_URL 指定，结尾带斜线。VEILLINK_TEST_NO_PERMISSION=1 和 data 模式可验证无设备权限配对。VEILLINK_TEST_LAN=1 使用首个私网 IPv4。VEILLINK_TEST_MASK_ADDRESS=1 模拟隐藏发送端地址。WebBridge 支持 VEILLINK_TEST_WIDTH、VEILLINK_TEST_FPS 和 VEILLINK_TEST_HOLD（最小化持续毫秒数）。

在独立 Android 15 模拟器测试时，设置 VEILLINK_TEST_EMULATOR 为该实例的 emulator-编号，使用 VEILLINK_WEB_PORT 指定本地测试端口，通过 adb reverse 映射后运行 `node tests/WebCheck.cjs edge android all` 或 WebBridge。测试会控制该模拟器的 Chrome，请使用空白测试实例。Windows 上的 WebKit 布局检查不等于 iPhone 实机媒体测试。

## 自动化验证

在 Windows 构建完成后，可单独执行 `./tests/CameraFormats.ps1`。它直接加载 32 位和 64 位相机 DLL，测试格式协商。不会注册设备、启动采集图或读取像素。也可传入 `-CameraDirectory` 验证解压后的发布包。

使用 `./tests/CameraFormats.ps1 -Pixels` 追加 32 位和 64 位的合成画面测试，需要 Python 3.8+ 和 PATH 中的 FFmpeg。测试直接编译相机源文件，使用独立共享内存和 DirectShow 测试接收引脚，检查图像、帧长、时间戳、过期、黑屏、按进程限制和恢复。具体覆盖见 [格式表](Formats.md)。

Windows 0.2.1 的合成画面测试还会检查 VRChat 的三个简化 DirectShow 格式。64 位构建提供 ObsOutputTest，用独立的测试通道验证 20 帧和 30 帧的 NV12 输出、画面方向、色度、重复启动、程序限制、过期处理、停止清屏和快速重连。它不占用系统的 OBS 虚拟相机，也无需安装 OBS Studio。

```powershell
$buildRoot = if ($env:VEILLINK_WORK) { $env:VEILLINK_WORK } else { '.build' }
cmake --build "$buildRoot/native-x64" --config Release --target ObsOutputTest
& "$buildRoot/bin/ObsOutputTest.exe"
```

## Windows 11 系统相机

`windows/system` 使用 [MFCreateVirtualCamera](https://learn.microsoft.com/en-us/windows/win32/api/mfvirtualcamera/nf-mfvirtualcamera-mfcreatevirtualcamera) 在当前用户会话创建临时设备。安装包将 VeilLinkSource.dll 注册到本机，Windows [Camera Frame Server](https://learn.microsoft.com/en-us/windows-hardware/drivers/stream/frame-server-custom-media-source) 通过本地管道向接收端按需取帧。每次开启使用新的通道标识，只处理视频。系统相机使用独立的共享内存版本标记，普通 DirectShow 组件和 OBS 兼容工具不会读取这种帧。切换模式会改变传输代次，旧会话无法继续。启动时或输出期间检测到指定程序限制都会停止共享。用户会话内其他有权限的应用也能打开这个设备。

0.2.1 接收端沿用 0.1.5 的系统组件和管道协议。画面过期（250 毫秒）或解码器重置时，发布端只发黑帧，设备持续运行。重置解码器会清掉无效帧，保留同一连接中仍有效的关键帧。手机断开、停传、重连时会清除旧帧并重置解码器，系统相机保留原通道和输出规格。仅当有新视频时恢复画面。手动停止、锁定或改变读取范围会终止共享。普通相机和 OBS 的超时策略保持不变。

构建后可先运行进程内测试。它通过未注册的 DLL 和 Media Foundation Source Reader 检查 NV12、YUY2、0.1.4 默认尺寸兼容性、720p / 60、1080p / 120、4K / 60、竖屏、非整齐宽度、无效尺寸、帧间隔、横竖屏留边、无输入、限制、锁定、黑帧、同一读取器跨多次断流恢复、长时间黑屏、时钟回绕和释放。计时包含读回合成像素的开销。它不会创建 Windows 设备。

```powershell
$buildRoot = if ($env:VEILLINK_WORK) { $env:VEILLINK_WORK } else { '.build' }
cmake --build "$buildRoot/native-x64" --config Release --target SystemCameraTest
& "$buildRoot/bin/SystemCameraTest.exe" (Resolve-Path "$buildRoot/bin/VeilLinkSource.dll").Path
```

另有需要管理员安装组件的可选集成测试。请在未直播且没有运行相机客户端的测试环境中进行。先安装构建目录下的 `bin/VeilLink-WindowsCamera.msi`，再使用有 DirectShow 支持的 FFmpeg 和 Python 3 执行下列命令。脚本只读取名为 VeilLink Test 的临时合成相机，各档位采集 8 帧，核对尺寸、帧率请求、颜色和设备释放。可以在命令末尾指定一组或多组规格，例如 1280x720x60 1920x1080x120。测试不卸载 MSI。

```powershell
cmake --build "$buildRoot/native-x64" --config Release --target SystemDeviceTest
python tests/system_device.py "$buildRoot/bin/SystemDeviceTest.exe"
```

0.1.4 在 Windows 11 实机测试中，VRChat 直接选择 VeilLink (Windows 虚拟摄像头) 后确认表情跟随，测试时没有使用 OBS 虚拟相机。旧 DirectShow 设备在同一环境里仍出现不兼容或占用提示，未观察到游戏调用该组件。具体原因尚未确定。

## 接收端与 DirectShow 检查

需要排查原生相机打不开时，运行 `python tests/camera_events.py --seconds 90`，期间重新打开 VeilLink Camera。脚本输出本机进程编号、打开和协商步骤、格式、首帧状态和错误码。工具只使用临时共享内存，不保存画面、声音或路径。若组件没有收到请求，监视器也不会记下事件。该工具无法诊断第三方相机。

UiCheck 在独立的测试组件中检查设置、NV12 首选项的保存和重启恢复，使用随机的回环端口。运行其余涉及正式视频通道的测试前请先退出运行中的 VeilLink。测试使用独立的配对数据、回环地址、合成音视频或模拟器。端口 47382 需要空闲。

```powershell
./tests/BuildHost.ps1
./tests/UiCheck.ps1
./tests/Loopback.ps1
```

- BuildHost 编译隔离的测试接收端并检查 PCM 单双声道、音量和限幅。
- UiCheck 以隐藏窗口渲染界面并检查配对、紧急锁定和规则的重启持久性，以及撤销配对。通过隔离的合成输入测试主窗口模式说明、模式互斥、档位记忆、跟随输入、首页和设置同窗切换、保持传输、放弃修改、系统相机启停、程序限制、断开后黑屏、未配对与纯音频输入、TLS 回环重连和紧急切断，跳过创建真实设备。测试截图保存在构建目录的 check 下。不要把含配对二维码的图片发布到仓库。
- Loopback 需要 Python 3，检查 TLS 证书匹配、配对确认、拒绝错误凭据和第二台发送端、声道分离、心跳、异常音频参数以及紧急切断。临时接收端只监听回环地址。

以下两项需要在未注册 VeilLink Camera 的独立测试账户中依次运行。测试会为当前用户临时注册相机并在结束时注销。请不要和其他接收端、相机测试同时运行。

```powershell
./tests/Registration.ps1
python tests/camera_smoke.py .build/bin
```

Registration 使用接收端的注册逻辑并从 x64 和 x86 进程分别激活 DirectShow COM 类。camera_smoke 需要 64 位 Python、PyAV、NumPy，以及支持 DirectShow 和 libx264 的 FFmpeg。它通过合成画面验证 RGB24、YUY2、NV12、旋转留边、指定进程读取、无新帧转黑以及紧急切断后旧会话无法继续输出。

## Android 端到端测试

仅使用全新、可丢弃的 AVD，模拟前后摄像头，禁用宿主麦克风和音频透传，确保 adb 在 PATH 中。测试会修改模拟器的旋转设置、授权相机和录音、建立反向隧道。不要使用含真实数据的设备。先安装刚生成的 APK，确认是首次启动状态。下面的序列号按本地模拟器调整。

```powershell
adb -s emulator-5554 install .build/bin/VeilLink.apk
./tests/Loopback.ps1 -Emulator emulator-5554 -WithDirectShow
```

`-WithDirectShow` 会临时注册并读取虚拟摄像头，需要满足相机测试的前置条件。测试默认使用手动配对、720p、30 fps，可选后置 640 × 480、前置 2× 变焦。自动化脚本对这些模拟器能力和屏幕布局有依赖。另可用 `android_smoke.py --qr` 连接已经运行的测试接收端，此时模拟器后置镜头应显示该次会话生成的临时二维码。

## Windows 0.1.1 的 Unity 兼容性

Unity 2022.3.22f1 的独立 WebCamTexture 测试中，应用会先调用 GetFormat，修改请求中的子类型、宽高和帧间隔，再以旧的 RGB24 位深、压缩方式和缓冲区大小请求 YUY2。0.1.0 拒绝了这种配置，导致启动失败。现在 SetFormat 只提取所选模式，重新计算格式结构、图像大小和采样大小。真正连接引脚时仍检查像素格式和缓冲区长度。

测试使用独立的测试相机标识和合成 720 × 1280 输入。在 800 × 600 / 30、640 × 480 / 20、320 × 240 / 15、176 × 144 / 5、640 × 480 / 30、1280 × 720 / 30、1920 × 1080 / 30 下均连续收到更新。最低档请求宽度 177 时，Unity 选择了相机提供的偶数宽度 176。档位参考 [VRChat 官方 Wiki](https://wiki.vrchat.com/wiki/Selfie_Expression)。这些是摄像头采集测试结果，实际游戏的面部追踪效果还取决于运行环境和模型。

## 0.1.0 的验证范围

| 运行环境 | 实际检查 |
| --- | --- |
| Android 10 模拟器 | 手动配对、自动回退单声道、前置与后置、分辨率和变焦记忆。相机与麦克风分别在未授予另一项权限时独立传输。熄屏后取景解码器释放，视频继续传输，亮屏不自动打开取景。 |
| Android 15 模拟器 | 模拟镜头扫描配对码、48 kHz 双声道路径、横竖屏、静音、取景开关、后台、切断、恢复视频后手动重新开麦。 |
| Windows 11 x64 | 32 / 64 位相机注册及 COM 激活，FFmpeg 实际读取模拟器发来的测试图，打开和关闭取景后持续有图。仅音频和停止时黑屏。合成左右声道使用不同电平验证。 |

尚未覆盖实体手机的超广角、物理立体声分离度、厂商省电策略、实际 USB 共享与无线网络、VB-CABLE 驱动到具体应用的声音输出，以及具体面捕软件的兼容性。模拟器和合成视频的结果不能用于承诺真机延迟、帧率或续航。

## 0.1.8 无线麦克风

Windows 常规构建包含 VeilMic.dll 和 VeilMic32.dll。两者是按用户注册的 DirectShow 音频源，按 10 ms 分块读取当前会话共享内存。每个消费者拥有独立游标。静音、切换和断开时清空缓冲区，最后一次写入超过 150 ms 后只输出零。用户会话中其他进程也可访问，不提供应用级声音隔离。

在 native-x64 和 native-Win32 构建目录分别运行 `cmake --build . --config Release --target MicrophoneTest`，再运行 bin 目录中的 MicrophoneTest.exe 和 MicrophoneTest32.exe。测试使用进程专用映射和合成 PCM。tests/UiCheck.ps1 另用回环 TLS 连接检查真实接收线程、单声道复制、静音与断开。

### Windows 11 x64 系统麦克风（USB/IP）

正式打包使用公开的 usbip-win2 0.9.8.1 已签名安装器、BSD 许可证与 usbip-audio 的 MIT 代码。运行 `tools/UsbMicrophone.ps1 -Test` 构建 Rust 组件并对真实本地 USB/IP 数据包验证左右声道、静音、断流超时和重连。需要 Rust 1.88 或更新版本及 Visual Studio C++。`tools/Windows.ps1` 的完整构建会调用此脚本。手机仍使用已有 TLS 局域网传输，USB/IP 只监听电脑本机回环地址。

在测试机装好随包 USB/IP 驱动后，可运行 `SystemMicrophoneTest.exe` 检查 Windows 录音设备枚举、实际双声道采集和停传静音。该测试只送入合成 PCM。

### 自研 WaveRT 驱动实验

使用 Visual Studio 2022、SDK 10.0.26100.0 与 Microsoft.Windows.WDK.x64 10.0.26100.6584。解压 NuGet 包的 `c` 目录，保留 Inf2Cat.exe 同目录的 DLL 和 XML。运行 `./tools/Microphone.ps1 -Wdk <包内 c 目录>`。构建会运行 InfVerif 和 Inf2Cat，并生成 `VeilMic-submission.cab`。

系统驱动通过 PortCls WaveRT 暴露 48 kHz 双声道录音端点。VeilLink 向 Root\VeilLinkMic 的 Wave 接口发送 PCM。输出默认关闭，手动选中系统麦克风输出后才发送音频。断线或静音会重置输入缓冲区。

这个实验驱动未送签，未包含在正式构建或发布包中。安装器与驱动源码仅作为实验保留。当前发布包使用上面的 USB/IP 方案。
