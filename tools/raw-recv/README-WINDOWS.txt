Switch Frame Tap - Windows 查看器（简体中文汉化版）
===================================================

通过 USB-C 数据线或局域网在电脑上观看并操控你的 Nintendo Switch。

首次配置：安装 USB 驱动（仅需一次）
-----------------------------------
Windows 需要先为 Switch 设备安装通用 WinUSB 驱动，查看器才能通过 USB 通信。请按以下步骤操作：

  1. 在 Switch 端：安装 Switch Frame Tap（同版本的 Switch 端整合包），重启主机，
     在掌机模式下用 USB-C 数据线将 Switch 连接到此电脑。
  2. 下载并运行 Zadig：https://zadig.akeo.ie/
  3. 点击菜单 Options -> List All Devices（列出所有设备）。
  4. 在下拉列表中选择 "Switch Frame Tap"（USB ID 为 1209 5F1E）。
     请务必核对设备名称与 ID，切勿误选鼠标、键盘或其他设备！
  5. 将右侧目标驱动设为 "WinUSB"，点击 "Install Driver"（或 "Replace Driver"），
     等待安装完成即可。

该操作仅针对 Switch Frame Tap 的 USB ID 绑定驱动，不会影响电脑上的其他设备。
提示：只有在 Switch 系统模块运行期间（主机开机几秒后），Zadig 列表中才会出现该设备。

日常使用
--------
双击运行 SwitchFrameTap.exe。窗口会显示当前连接状态与常用快捷键提示；一旦 Switch 上
有游戏运行，画面会自动显示。当 Switch 重启或拔插数据线后，查看器也会自动重连。

常用快捷键：
  - Esc          打开/关闭设置面板（也可退出全屏）
  - F11 / 双击 / 鼠标中键   切换全屏显示
  - 全屏下       Alt+左键拖动可平移画面，Ctrl+滚轮缩放，Ctrl+点击重置位置
  - Tab          切换 USB / 网络连接模式
  - I            （网络等待界面）手动输入 Switch IP 地址
  - R            开始 / 停止录制 MP4 视频
  - M            游戏声音静音 / 取消静音
  - O 或 F3      切换性能监控浮层（关闭 -> FPS -> 图表 -> 完整信息）
  - P            快速打开画面调节（亮度、对比度、饱和度、伽马、锐度）
  - G            快速打开手柄与键鼠控制设置
  - U            切换画面超分辨率（关闭 / FSR 1 / NIS / RTX VSR）
  - F9           切换超分锐度（40% / 70% / 100%）
  - Y            切换 OpenGL 超分渲染缩放倍率（自动 / 150% / 200% / 300%）
  - V            开关垂直同步（Vsync）
  - A            锁定/解除 16:9 窗口宽高比
  - B            切换无边框窗口（开启后可直接拖动画面移动窗口）

网络模式（底座模式游玩）
------------------------
在 Switch 端的 Switch Frame Tap 管理应用中开启 "Network streaming"（网络串流）并重启
Switch。只要 Switch 与电脑处于同一局域网（Wi-Fi 或底座有线网口），SwitchFrameTap.exe
便会自动搜索并连接主机——无需连接 USB 线，也无需安装 Zadig 驱动。
首次使用时若弹出 Windows 防火墙提示，请务必勾选允许"专用网络"访问，否则查看器无法收到
Switch 广播信号。无线串流建议连接信号良好的 5 GHz Wi-Fi（推荐中等画质）或使用底座有线网口。

屏幕录制
--------
按 R 开始录制，再按一次 R 停止。录制会从下一个关键帧开始（通常在 1 秒内），默认保存为 MP4
文件到系统的"视频\Switch Frame Tap"文件夹中：视频轨道直接无损保存主机发来的 H.264 画面，
音频编码为 AAC。录制期间画面左上角会显示红点与计时。1080p 高画质每秒约 10 MB（每分钟约
600 MB）；当磁盘剩余空间不足时会自动安全停止并保存文件。

如果窗口标题栏或主界面提示"缺少 USB 驱动"，请按上方 Zadig 教程完成驱动安装。

请保持目录内的 DLL 动态库与 SwitchFrameTap.exe 处于同一文件夹下，不要单独移动 exe。

汉化说明
--------
本汉化版基于官方开源项目 v0.7.23 (GPL-2.0) 编译制作，保留了全部原始功能与配置文件兼容性。
汉化仓库（源码与更新）：https://github.com/GuoDongG/switch-frame-tap-zh
上游原版项目：https://github.com/TomasUribe/switch-frame-tap
