# Antigravity Quota Display (Guition ESP32-S3-4848S040)

将 **Guition ESP32-S3-4848S040**（4 英寸 480×480 电容触摸屏，ESP32-S3-N16R8，CH340 串口）打造成桌面 **Antigravity 额度 & 时钟状态屏**，通过 USB 串口实时同步，无需为开发板配置 Wi-Fi。

## 主要特性

- **官方合规数据源**：完全基于 Google 官方 `agy usage --json`（复用你自己的登录态），不使用 Win-CodexBar 或任何借凭据探测工具，不读取、保存或外传任何凭据、token 或 cookie。
- **简洁桌面仪表盘（480×480 LVGL 暗色 UI）**：
  - 顶部栏内置 Antigravity 透明底彩色 Logo、在线状态指示点、触摸旋转按钮 `ROT`（0°/90°/180°/270°）与亮度切换（`100% / 75% / 45% / 20%`），设置自动保存至 NVS 掉电不丢。
  - 大号实时数字时钟 + 日期星期卡片（免 Wi-Fi，由 PC 经串口自动对时，板端每秒本地走表）。
  - 默认精简仅显示 **Gemini（5h / 7d）** 额度与重置倒计时，也可通过 `--all-models` 显示 Claude / GPT 等第三方模型分组（界面自动缩放卡片高度）。
- **低延迟与断线自动恢复**：默认每 **15 秒**轮询一次额度、每 **10 秒**发送保活心跳、板端每 **1 秒**本地更新倒计时与时钟；USB 拔插后自动重连恢复。
- **电脑睡眠自动关屏 / 唤醒自动亮屏**：
  - PC 发送端监听 Windows 电源广播（`WM_POWERBROADCAST`）与显示器状态（`GUID_CONSOLE_DISPLAY_STATE`），睡眠或熄屏时立即发送 `sleep` 指令关闭背光，唤醒时秒亮并刷新数据。
  - ESP32 内置 **45 秒**心跳超时兜底熄屏（适配关机/休眠后主板 USB 仍带电的场景）；熄屏期间轻点屏幕可临时亮屏 **15 秒**查看时间。

---

## 目录结构

```text
antigravity-quota-display/
├── firmware/                  # PlatformIO ESP32-S3 固件（Arduino_GFX + LVGL 8 + ArduinoJson 7）
│   ├── platformio.ini
│   ├── default_16MB.csv
│   ├── include/lv_conf.h
│   └── src/
│       ├── agy_logo.h         # 34x34 Antigravity 透明底 RGB565 图标
│       ├── display_cfg.h      # Guition 4848S040 ST7701S RGB + GT911 引脚定义
│       ├── ui.h / ui.cpp      # 480x480 暗色卡片 UI 与本地时钟/倒计时
│       └── main.cpp           # 串口 NDJSON 协议、触摸交互、睡眠/唤醒与 NVS 持久化
├── pc-sender/                 # PC 侧采集与串口推送脚本（Python 3 + pyserial）
│   ├── sender.py
│   ├── requirements.txt
│   ├── run_sender.bat         # 前台运行（带日志窗口）
│   └── start_background.vbs   # 后台静默运行（适合开机自启）
├── LICENSE
└── README.md
```

---

## 快速开始

### 1. 准备硬件与依赖

- **硬件**：Guition ESP32-S3-4848S040（ST7701S RGB 屏 + GT911 触摸 + CH340 串口），使用支持数据传输的 USB-C 线连接电脑。
- **Windows 驱动**：确认设备管理器出现 `USB-SERIAL CH340 (COMx)`（如未识别请先安装 CH340 驱动）。
- **Antigravity CLI (`agy`)**：
  ```powershell
  irm https://antigravity.google/cli/install.ps1 | iex
  agy --version
  agy usage --json
  ```
- **Python 依赖**：
  ```powershell
  py -3 -m pip install -r pc-sender/requirements.txt
  ```

### 2. 刷写 ESP32-S3 固件

> 刷机前请关闭正在运行的 `sender.py` 或串口监视器，并确认目标 `COMx` 确为 Guition 4848S040（CH340）。

#### 方式 A：直接刷入 Release 预编译固件（推荐）

从 [Releases](../../releases) 下载以下文件：
- **首次全量刷写**：`firmware.factory.bin`（已包含 bootloader、分区表、`boot_app0` 与主程序）
  ```powershell
  py -3 -m esptool --chip esp32s3 --port COMx --baud 460800 write_flash 0x0 firmware.factory.bin
  ```
- **仅升级主程序**：`firmware.bin`
  ```powershell
  py -3 -m esptool --chip esp32s3 --port COMx --baud 460800 write_flash 0x10000 firmware.bin
  ```

#### 方式 B：从源码使用 PlatformIO 编译刷写

```powershell
cd firmware
pio run
pio run -t upload --upload-port COMx
```

### 3. 启动 PC 发送端

- **前台运行（调试/看日志）**：双击 `pc-sender\run_sender.bat`
- **后台静默运行**：双击 `pc-sender\start_background.vbs`（日志写入 `pc-sender\sender.log`）
- **Windows 开机自启**：
  1. 按 `Win + R`，输入 `shell:startup` 回车打开“启动”文件夹。
  2. 为 `pc-sender\start_background.vbs` 创建快捷方式并拖入该文件夹即可。

---

## 常用命令行参数

```powershell
# 仅测试 agy usage --json 解析与时间注入，不打开串口
py -3 pc-sender/sender.py --dry-run

# 指定串口与轮询间隔（默认自动识别 CH340、15 秒间隔）
py -3 pc-sender/sender.py --port COMx --interval 15

# 同时显示第三方模型分组（Claude / GPT）
py -3 pc-sender/sender.py --port auto --all-models

# 单次推送后退出
py -3 pc-sender/sender.py --port auto --once

# 手动测试熄屏 / 亮屏
py -3 pc-sender/sender.py --port auto --send-cmd sleep
py -3 pc-sender/sender.py --port auto --send-cmd wake
```

---

## 故障排查

| 现象 | 可能原因 | 解决方法 |
| --- | --- | --- |
| 重启电脑后小屏幕黑屏 | `sender.py` 未开机自启，45 秒超时自动熄屏 | 将 `start_background.vbs` 快捷方式放入 `shell:startup`，或手动运行它 |
| 屏幕显示 `Waiting for PC...` | 发送端未启动或串口被占用 | 关闭串口监视器/刷机工具，运行 `run_sender.bat` 或查看 `pc-sender\sender.log` |
| 屏幕提示 `Quota Source Error` | `agy` 登录态过期或网络不可用 | 在终端执行 `agy usage` 检查并重新登录 |
| 找不到 CH340 串口 | 纯充电线或缺少驱动 | 更换数据线，确认设备管理器中 `USB-SERIAL CH340 (COMx)` 正常 |
| 刷机报 `Failed to connect` | 串口占用或未进入下载模式 | 关闭 `sender.py`；按住 `BOOT` 短按 `RESET` 后松开 `BOOT` 重试 |
| 顶部圆点变黄显示 `STALE` | 超过 3 分钟未收到 PC 数据 | 确认电脑未睡眠且 `sender.py` 正在运行 |
| 方向与支架不匹配 | 初始方向为 0° | 轻触屏幕右上角 `ROT` 按钮旋转（自动存入 NVS） |

---

## 声明与协议

- 本项目为非官方社区工具，仅调用 Google 官方 `agy usage --json` CLI 输出。
- `firmware/src/agy_logo.h` 源自 Google Antigravity 公开图标，仅用于个人桌面显示展示，相关商标与版权归 Google 所有。
- 源码基于 [MIT License](LICENSE) 开源。
