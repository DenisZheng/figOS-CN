<h1 align="center">figOS-CN</h1>

<p align="center">
  为 ESP32-S3 圆屏手表打造的中英双语系统，内置「墨刻」表盘、任务灯和小智语音助手。<br>
  A bilingual OS for round ESP32-S3 watches with <b>Ink Dial</b>, <b>Agent Lamp</b> and <b>Xiaozhi</b> voice chat.
</p>

<p align="center">
  <a href="#简体中文">简体中文</a> · <a href="#english">English</a> ·
  <a href="#应用截图-app-screenshots">应用截图 / Screenshots</a> ·
  <a href="#适配开发板-supported-boards">适配开发板 / Supported boards</a> ·
  <a href="#quick-start">快速开始 / Quick start</a> ·
  <a href="https://github.com/lcoutodemos/figOS">上游 / Upstream</a>
</p>

<p align="center">
  <img src="docs/images/readme/cn/ink-device.png" width="360" alt="墨刻实机表盘，中央显示 39 秒，左侧时间 9:28，右侧日期 12/26。Ink Dial captured on the Waveshare 1.75C."><br>
  <b>墨刻 · Ink Dial</b><br>
  <sub>Waveshare ESP32-S3-Touch-AMOLED-1.75C · 466 × 466 · 实机屏幕回读 / Device capture</sub>
</p>

## 应用截图 App screenshots

### 任务灯 · Agent Lamp

<p align="center">
  <img src="docs/images/readme/cn/agentlamp-working.png" width="23%" alt="任务灯：Codex 已运行 1 分 18 秒，另有一个活跃会话 / Agent Lamp: Codex running for 1:18 with one other active session">
  <img src="docs/images/readme/cn/agentlamp-waiting.png" width="23%" alt="任务灯：锅铲托起煎蛋，pi 正在等你回答 / Agent Lamp: a spatula lifts the egg while pi waits for input">
  <img src="docs/images/readme/cn/agentlamp-error.png" width="23%" alt="任务灯：煎蛋焦黑冒烟，Claude Code 任务出错 / Agent Lamp: a burnt egg signals a Claude Code error">
  <img src="docs/images/readme/cn/agentlamp-done.png" width="23%" alt="任务灯：煎蛋撒上葱花，绿色对勾表示 WorkBuddy 已完成任务 / Agent Lamp: a garnished egg and green check mark show that WorkBuddy finished"><br>
  <sub>运行中 · 等待操作 · 出错 · 已完成 &nbsp; / &nbsp; Working · Needs input · Error · Done</sub>
</p>

[通过 figOS Link 连接电脑](link/examples/agent-lamp/README.md)后，看一眼锅里的煎蛋就知道 AI 助手的任务进度。看到锅铲和问号时，请回电脑回答问题或审批。

[Connect your computer via figOS Link](link/examples/agent-lamp/README.md) to follow your AI agents on the watch. The spatula and question mark mean an agent needs an answer or approval on your computer.

### 小智 · Xiaozhi

<p align="center">
  <img src="docs/images/readme/cn/xiaozhi-ready.png" width="23%" alt="小智：微笑等待，点「说话」开始对话 / Xiaozhi: smiling and ready to talk">
  <img src="docs/images/readme/cn/xiaozhi-listening.png" width="23%" alt="小智：正在听，顶部亮起绿色麦克风 / Xiaozhi: the green microphone shows that Xiaozhi is listening">
  <img src="docs/images/readme/cn/xiaozhi-thinking.png" width="23%" alt="小智：抬眼思考，右上角显示加载动画 / Xiaozhi: looking up while preparing a reply">
  <img src="docs/images/readme/cn/xiaozhi-speaking.png" width="23%" alt="小智：正在回答，底部可点「打断」 / Xiaozhi: speaking with an Interrupt button at the bottom"><br>
  <sub>已就绪 · 正在听 · 思考中 · 正在说 &nbsp; / &nbsp; Ready · Listening · Thinking · Speaking</sub>
</p>

在 Waveshare 1.75C 上[启用小智](#使用小智)后，等绿色麦克风亮起再说话。小智回答时，短按上键就能打断它，接着提问。

[Set up Xiaozhi](#talk-to-xiaozhi) on the Waveshare 1.75C. Speak when the green microphone appears. Press the top button during a reply to interrupt and ask a follow-up question.

## 适配开发板 Supported boards

figOS-CN 沿用上游的两款开发板配置。想复现首页的「墨刻」表盘，推荐 **Waveshare 1.75C 的 32 MB Flash 版本**。

This fork keeps both upstream board profiles. For the Ink Dial experience shown above, choose the **Waveshare 1.75C with 32 MB of flash**.

<table>
<tr>
  <th width="50%"><a href="https://www.waveshare.com/esp32-s3-touch-amoled-1.75c.htm">Waveshare ESP32-S3-Touch-AMOLED-1.75C</a></th>
  <th width="50%"><a href="https://www.elecrow.com/crowpanel-1-28inch-hmi-esp32-rotary-display-240-240-ips-round-touch-knob-screen.html">Elecrow CrowPanel 1.28″ Rotary Display</a></th>
</tr>
<tr>
  <td align="center"><img src="docs/images/readme/real-maze.webp" height="260" alt="倾斜微雪开发板控制重力迷宫 / Tilt Maze on the Waveshare 1.75C"></td>
  <td align="center"><img src="docs/images/readme/real-knob.webp" height="260" alt="转动 CrowPanel 旋钮控制灯光 / Using the CrowPanel knob and LEDs"></td>
</tr>
<tr>
  <td align="center"><b>figOS-CN 已实机验证</b><br>Tested on hardware with figOS-CN</td>
  <td align="center"><b>上游已适配，figOS-CN 尚未实机验证</b><br>Supported upstream; not yet hardware-tested with figOS-CN</td>
</tr>
<tr>
  <td align="center">ESP32-S3 · <b>32 MB Flash</b> · 8 MB PSRAM<br>1.75″ AMOLED · 466 × 466</td>
  <td align="center">ESP32-S3 · <b>16 MB Flash</b> · 8 MB PSRAM<br>1.28″ IPS LCD · 240 × 240</td>
</tr>
<tr>
  <td valign="top">圆形触摸屏、双按键、QMI8658 运动传感器、扬声器、双麦克风、AXP2101 电量计。<br>Round touchscreen, two buttons, QMI8658 motion sensor, speaker, two microphones and AXP2101 battery gauge.</td>
  <td valign="top">圆形触摸屏、可按压旋钮、5 颗 RGB 灯。没有运动传感器、扬声器、麦克风或电量计。<br>Round touchscreen, pushable rotary dial and five RGB LEDs. No motion sensor, speaker, microphone or battery gauge.</td>
</tr>
<tr>
  <td align="center"><a href="tools/figos/profiles/waveshare-amoled-1.75c.json"><code>waveshare-amoled-1.75c</code></a></td>
  <td align="center"><a href="tools/figos/profiles/crowpanel-1.28.json"><code>crowpanel-1.28</code></a></td>
</tr>
</table>

两段实机演示来自上游 figOS。两款板均无独立实时时钟或振动马达。[板型目录](tools/figos/profiles/)中的 M5Stack Dial、Waveshare 1.43 和 2.06 仅有规划配置，目前不支持刷写。

Both clips show upstream figOS on real hardware. Neither board has a dedicated real-time clock or vibration motor. The [profiles](tools/figos/profiles/) for M5Stack Dial, Waveshare 1.43 and 2.06 are planning notes only, not supported flash targets.

## 简体中文

**figOS-CN** 是基于 [figOS](https://github.com/lcoutodemos/figOS) 独立维护的非官方分支，保留了原有表盘、应用启动器、通知、快捷设置、卡片和 figOS Link。

### 戴上「墨刻」

长按当前表盘，左右滑到 **墨刻**，轻点预览即可启用。想换回原来的表盘，重复这一步就行。

<p align="center">
  <img src="docs/images/readme/cn/ink-picker.png" width="29%" alt="在表盘选择器中找到墨刻 / Find Ink Dial in the picker">
  <img src="docs/images/readme/cn/ink-editor.png" width="29%" alt="编辑天气和电池两个位置 / Edit the weather and battery slots">
  <img src="docs/images/readme/cn/ink-en.png" width="29%" alt="英文版墨刻表盘 / Ink Dial in English"><br>
  <sub>选择表盘 · 编辑信息位 · 英文显示 &nbsp; / &nbsp; Face picker · Slot editor · English preview</sub>
</p>

米白底上，中央的大数字每秒跳动一次。左边读时分，右边看日期，左上角的数字圈出今天是星期几。六点钟方向藏了一颗小足球。

- **点上方的天气**打开预报，**点下方的电量**查看电池状态。在表盘选择器中点 **编辑**，可以换掉这两个位置的内容。
- 在 **设置 → 语言** 切换简体中文或 English。系统默认简体中文，重启后记住你的选择。内置字库按界面用字裁剪，固件只包含这两种语言。

### 天气跟着你选的地方走

打开 **天气**，点顶部的地名。可以直接挑城市，也可以在地图上查好坐标再输入。

<p align="center">
  <img src="docs/images/readme/cn/language.png" width="23%" alt="简体中文和英语 / Language settings">
  <img src="docs/images/readme/cn/places.png" width="23%" alt="自动定位和手动选择 / Weather location options">
  <img src="docs/images/readme/cn/cities.png" width="23%" alt="从广东的城市列表选择深圳 / Pick a city in Guangdong">
  <img src="docs/images/readme/cn/latitude.png" width="23%" alt="双滚轮输入纬度 / Set latitude with two wheels"><br>
  <sub>语言 · 地点 · 城市 · 经纬度 &nbsp; / &nbsp; Language · Places · Cities · Coordinates</sub>
</p>

| 方式 | 工作原理 |
| --- | --- |
| 自动定位 | 默认关闭。开启后通过 [ipwho.is](https://ipwho.is/) 按公网 IP 估算城市，不使用 GPS，也不发送 Wi-Fi 名称或密码。定位失败时保留原地点。 |
| 中国城市 | 本地列表按 34 个省级地区分组，收录 152 个城市的近似中心坐标。选城市不需要联网。 |
| 手动经纬度 | 用双滚轮依次设置纬度、经度并保存。手动输入或选择城市后，自动定位会关闭。 |

获取预报仍需联网，天气应用会把所选地点的经纬度发给 [Open-Meteo](https://open-meteo.com/)。

### 默认固件里有什么？

1.75C 默认固件包含 **11 个应用**：计时器、轨道、番茄钟、2048、水平仪、天气、重力迷宫、控制器、笔记、[任务灯](link/examples/agent-lamp/README.md)和小智。「界面示例」已从默认固件移除，[源码](apps/playground/)仍在。带 RGB 灯的 CrowPanel 另有 Lamp。

从表盘上滑打开应用，下滑打开快捷设置，右滑看通知，左滑看卡片。应用内从左边缘向右滑动可返回。[figOS Link](link/README.md) 可在局域网内把手表上的应用与电脑配对。

### 系统蓝牙与 iPhone 通知

Waveshare 1.75C 支持 BLE，系统蓝牙和 iPhone 通知默认都关闭，两个开关互相独立。开启系统蓝牙不会自动广播或搜索；配对手机或搜索配件都要在表上明确选择。扫描最长 10 秒，手机配对最长 2 分钟；离开蓝牙页面或锁屏会取消尚未完成的配对和搜索。

1. 打开 **设置 → 蓝牙**，打开蓝牙后选择「配对新设备」。在 iPhone 的 **设置 → 蓝牙** 中选择 `figOS-CN`。两边显示的数字相同才在表上确认配对。
2. 配对完成后，在表上打开已配对设备，单独开启「同步 iPhone 通知」；再按提示允许 iPhone 共享系统通知。功能无需安装手机应用，只显示来电、信息（短信和 iMessage）及微信通知类型。手表只请求应用标识，不请求姓名、号码或正文。
3. 手表一次绑定一台 BLE 设备。重启后会在蓝牙开关开启时自动重连。关闭蓝牙会断开连接，但保留配对；通知同步开关也会保留其设置。更换设备前，在设备详情页点「取消配对」并确认，再在对端删除 `figOS-CN`。电脑的 Link 配对不受影响。

本机仅支持 BLE，不支持经典蓝牙音频。能否使用搜索到的配件取决于它支持的 BLE 协议，搜索到不代表功能兼容。开发板默认不加密 NVS，能读取 Flash 的人可能获取配对密钥；此构建关闭了崩溃内存转储。刷回旧固件前请先解除配对，单刷应用不会删除绑定。

### 使用小智

1. 连上 Wi‑Fi，打开「小智」。如果屏幕显示六位激活码，在 [xiaozhi.me](https://xiaozhi.me) 登录并添加设备，输入表上的号码。
2. 在「已就绪」页面短按上键，首次使用时允许麦克风。看到绿色麦克风标记再说话，语音会发送到小智云端。拒绝后可在「设置 → 应用 → 小智」重新允许。
3. 短按上键结束说话；在思考或播放时短按可打断并重新聆听。右滑退出。亮屏时长按上键约 0.5 秒即可唤起并聆听，当前页面已有长按操作时以它为先。快捷设置、菜单和弹窗打开时不会唤起小智。

## English

**figOS-CN** is an independently maintained, unofficial fork of [figOS](https://github.com/lcoutodemos/figOS). It keeps the original faces, launcher, notifications, quick settings, tiles and figOS Link.

### Try Ink Dial

Long-press the watch face, swipe to **墨刻 / Ink Dial** and tap the preview. You can switch back to any original face the same way.

The large digits count seconds against a warm ivory dial. Read hours and minutes on the left, the date on the right and the highlighted weekday at the upper left. Look for the little football at six o’clock.

- **Tap the weather** at the top for the forecast or **the battery** below the seconds for power details. Choose **Edit** in the picker to change either slot.
- The first boot is in Simplified Chinese. To switch, open **设置 → 语言 → English** (Settings → Language). The choice survives a restart. The firmware ships with these two languages and a compact Chinese font subset.

### Set a weather location

Open **Weather** and tap the place name at the top.

| Option | How it works |
| --- | --- |
| Auto location | Off by default. [ipwho.is](https://ipwho.is/) estimates the city from your public IP address, not GPS. The watch sends no Wi-Fi name or password. If lookup fails, it keeps the previous location. |
| China cities | Browse an offline list of 152 approximate city centres across 34 provincial-level regions. |
| Coordinates | Set latitude and longitude with the two wheels, then save. Entering coordinates or choosing a city turns off automatic location. |

Forecasts still need a network connection. Weather sends the selected coordinates to [Open-Meteo](https://open-meteo.com/).

### What's on the watch?

The default 1.75C firmware includes **eleven apps**: Timer, Orbit, Pomodoro, 2048, Level, Weather, Tilt Maze, Controller, Notes, [Agent Lamp](link/examples/agent-lamp/README.md) and Xiaozhi. Sample UI stays in [the source tree](apps/playground/) but is omitted from the default firmware. Lamp is available on the CrowPanel with RGB LEDs.

From the face, swipe up for apps, down for quick settings, right for notifications or left for tiles. Swipe right from the left edge to go back. [figOS Link](link/README.md) pairs device apps with a computer on your local network.

### System Bluetooth and iPhone alerts

On the Waveshare 1.75C, BLE and iPhone alerts are both off by default, with separate switches. Turning Bluetooth on does not start advertising or scanning. Pairing and accessory searches begin only after you select them on the watch. A search lasts up to 10 seconds and phone pairing up to two minutes; leaving the Bluetooth page or locking the watch cancels an unfinished operation.

1. Open **Settings → Bluetooth**, turn Bluetooth on and choose **Pair new device**. On iPhone, select `figOS-CN` in **Settings → Bluetooth**. Confirm on the watch only when both devices show the same number.
2. After pairing, open the paired device on the watch and turn on **Sync iPhone alerts**. Follow the prompt on iPhone to share system notifications. No companion app is needed. The watch shows call, Messages (SMS and iMessage) and WeChat alert types. It requests only the app identifier, never names, numbers or message text.
3. The watch stores one BLE device at a time. It reconnects after a restart when Bluetooth is enabled. Turning Bluetooth off disconnects but keeps the pairing; the alert-sync setting is kept separately. To change devices, choose **Unpair** in the device details and confirm, then remove `figOS-CN` on the other device. Computer pairings through Link are unaffected.

This watch supports BLE, not Bluetooth Classic audio. Compatibility depends on the BLE protocol a device supports; appearing in search does not mean its features are supported. The board's default NVS is not encrypted, so physical access to flash can expose pairing keys. Crash memory dumps are disabled in this build. Unpair before reverting to older firmware because flashing just the app preserves the bond.

### Talk to Xiaozhi

1. Connect to Wi-Fi and open Xiaozhi. If a six-digit code appears, sign in at [xiaozhi.me](https://xiaozhi.me) and add the watch using that code.
2. When ready, press the top button and allow microphone access. Speak when the green microphone appears. Voice audio goes to the Xiaozhi cloud service. To change the permission, go to Settings → Apps → Xiaozhi.
3. Press again to finish, or press while Xiaozhi is thinking or speaking to interrupt and start a new turn. Swipe right to exit. With the display awake, hold the top button for half a second to start from another screen, unless that screen already uses the hold. Quick settings, menus and dialogs block the shortcut.

## Quick start

**模拟器 / Simulator** · 先在电脑上体验，无需开发板或 ESP-IDF。Try it on your computer without a board or ESP-IDF.

```bash
git clone https://github.com/DenisZheng/figOS-CN.git
cd figOS-CN
bin/figos doctor
bin/figos sim
```

**墨刻演示 / Ink Dial demo** · 无窗口运行，生成表盘截图并测试两个触摸入口。Run the scripted demo headlessly to capture the face and exercise both tap targets.

```bash
bin/figos sim weather ink --no-video
```

**实机 / Hardware** · 按[安装指南](docs/getting-started.md)配置 ESP-IDF 5.5.2，运行 `bin/figos doctor --board`。首次刷写会覆盖原厂固件，请先备份，确认型号后只运行对应的一条刷写命令。

Follow the [setup guide](docs/getting-started.md) for ESP-IDF 5.5.2 and run `bin/figos doctor --board`. Back up the factory firmware first, then run **only the command for your board**.

| 开发板 / Board | 刷写命令 / Flash command |
| --- | --- |
| Waveshare 1.75C · 32 MB | `bin/figos-board flash --board waveshare-amoled-1.75c` |
| Elecrow CrowPanel 1.28″ · 16 MB | `bin/figos-board flash --board crowpanel-1.28` |

旧版生成的 `sdkconfig` 会覆盖新默认值。如果 1.75C 没有「蓝牙」设置入口，请先备份并移走旧配置，再用 ESP-IDF 5.5.2 重新构建。If the Bluetooth settings entry is missing on a 1.75C, back up and move aside the old `sdkconfig`, then rebuild with ESP-IDF 5.5.2.

刷写完成后运行 `bin/figos-board wifi` 配置网络。After flashing, use `bin/figos-board wifi` to connect to Wi-Fi.

Windows：使用 `bin\figos` 和 `bin\figos-board`。On Windows, use the `.cmd` launchers with backslashes.

## 开发与文档 / Development

| 入口 / Topic | 代码与说明 / Code and guides |
| --- | --- |
| 系统蓝牙 / System Bluetooth | [配对、搜索与 ANCS 通知 / Pairing, discovery and ANCS](components/figos/core/bluetooth.c) · [设置界面 / Settings UI](components/figos/sys/bluetooth_ui.c) |
| 翻译 / Translations | [TSV 词表 / Tables](tools/fonts/) · [生成工具 / Generator](tools/fonts/build-i18n.py) · [语言测试 / Tests](tools/host/test_i18n.py) |
| 地点 / Locations | [定位与手动输入 / Location picker](apps/weather/location.c) · [城市数据 / Cities](apps/weather/cities.h) |
| 应用 / Apps | [教程 / Tutorial](docs/tutorial.md) · [应用开发 / Writing apps](docs/apps.md) · [控件 / Components](docs/components.md) · [API](AGENTS.md) |
| 维护 / Maintenance | [恢复 / Recovery](docs/recovery.md) · [已知问题 / Known issues](docs/known-issues.md) · [贡献 / Contributing](CONTRIBUTING.md) · [安全 / Security](SECURITY.md) |

本版基于 figOS 0.1 开发预览版，暂不支持 OTA 更新。「墨刻」主图和小智截图来自 Waveshare 1.75C 实机屏幕回读，任务灯等其余静态截图来自模拟器。

Based on the figOS 0.1 developer preview. OTA updates are not available yet. The Ink Dial hero image and Xiaozhi screenshots were captured on a Waveshare 1.75C. Agent Lamp and the other still images were captured in the simulator.

## 许可与致谢 / License and credits

感谢 [The figOS Authors](https://github.com/lcoutodemos/figOS) 的开源工作。本分支新增简体中文界面、墨刻表盘和天气选址功能，并调整了默认应用。上游项目未参与本分支的发布或背书。

Thanks to [The figOS Authors](https://github.com/lcoutodemos/figOS). This fork adds Simplified Chinese, Ink Dial and weather location options, and changes the default app selection. It is not an official or endorsed release of the upstream project.

- [Apache License 2.0](LICENSE) · [第三方声明 / Third-party notices](NOTICE) · [商标 / Trademarks](TRADEMARKS.md) · [上游说明与致谢 / Upstream README and credits](https://github.com/lcoutodemos/figOS/blob/b82f0420d1c4a9c386278a0101a6349d3eb4d0fb/README.md)
- 中文字体 / Chinese font: [Noto Sans SC](https://github.com/google/fonts/tree/d50d12f162efc7bde4ce60f64b03949c56c9f317/ofl/notosanssc) · [SIL Open Font License 1.1](components/figos/assets/fonts/Noto-OFL.txt)
- 天气数据 / Weather data: [Open-Meteo](https://open-meteo.com/) · [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) · 免费接口限非商业用途 / Free API for non-commercial use.
