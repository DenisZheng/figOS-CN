<h1 align="center">figOS-CN</h1>

<p align="center">
  为 ESP32-S3 圆屏手表打造的中英双语系统，带来全新的「墨刻」表盘。<br>
  A bilingual OS for round ESP32-S3 watches, featuring <b>Ink Dial</b>.
</p>

<p align="center">
  <a href="#简体中文">简体中文</a> · <a href="#english">English</a> ·
  <a href="#quick-start">快速开始 / Quick start</a> ·
  <a href="https://github.com/lcoutodemos/figOS">上游 / Upstream</a>
</p>

<p align="center">
  <img src="docs/images/readme/cn/ink-device.png" width="360" alt="墨刻实机表盘，中央显示 39 秒，左侧时间 9:28，右侧日期 12/26。Ink Dial captured on the Waveshare 1.75C."><br>
  <b>墨刻 · Ink Dial</b><br>
  <sub>Waveshare ESP32-S3-Touch-AMOLED-1.75C · 466 × 466 · 实机屏幕回读 / Device capture</sub>
</p>

<p align="center">
  <img src="docs/images/readme/cn/ink-picker.png" width="29%" alt="在表盘选择器中找到墨刻 / Find Ink Dial in the picker">
  <img src="docs/images/readme/cn/ink-editor.png" width="29%" alt="编辑天气和电池两个位置 / Edit the weather and battery slots">
  <img src="docs/images/readme/cn/ink-en.png" width="29%" alt="英文版墨刻表盘 / Ink Dial in English"><br>
  <sub>选择表盘 · 编辑信息位 · 英文显示 &nbsp; / &nbsp; Face picker · Slot editor · English preview</sub>
</p>

## 简体中文

**figOS-CN** 是基于 [figOS](https://github.com/lcoutodemos/figOS) 独立维护的非官方分支。这个版本在 Waveshare ESP32-S3-Touch-AMOLED-1.75C（32 MB Flash、8 MB PSRAM）上实测，保留了原有表盘、应用启动器、通知、快捷设置、卡片和 figOS Link。

### 戴上「墨刻」

长按当前表盘，左右滑到 **墨刻**，轻点预览即可启用。想换回原来的表盘，重复这一步就行。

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

1.75C 上有 **9 个应用**：计时器、轨道、番茄钟、2048、水平仪、天气、重力迷宫、控制器和笔记。「界面示例」已从默认固件移除，[源码](apps/playground/)仍在。带 RGB 灯的 CrowPanel 另有 Lamp。

从表盘上滑打开应用，下滑打开快捷设置，右滑看通知，左滑看卡片。应用内从左边缘向右滑动可返回。[figOS Link](link/README.md) 可在局域网内把手表上的应用与电脑配对。

## English

**figOS-CN** is an independently maintained, unofficial fork of [figOS](https://github.com/lcoutodemos/figOS). This version was tested on the Waveshare ESP32-S3-Touch-AMOLED-1.75C with 32 MB of flash and 8 MB of PSRAM. It keeps the original faces, launcher, notifications, quick settings, tiles and figOS Link.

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

The 1.75C runs **nine apps**: Timer, Orbit, Pomodoro, 2048, Level, Weather, Tilt Maze, Controller and Notes. Sample UI stays in [the source tree](apps/playground/) but is omitted from the default firmware. Lamp is available on the CrowPanel with RGB LEDs.

From the face, swipe up for apps, down for quick settings, right for notifications or left for tiles. Swipe right from the left edge to go back. [figOS Link](link/README.md) pairs device apps with a computer on your local network.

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

**实机 / Hardware** · 按[安装指南](docs/getting-started.md)配置 ESP-IDF 5.5.2。首次刷写会覆盖原厂固件，请先备份并确认板型。Follow the [setup guide](docs/getting-started.md) for ESP-IDF 5.5.2. Back up the board and check its model before flashing over the factory firmware.

```bash
bin/figos doctor --board
bin/figos-board flash
bin/figos-board wifi
```

Windows：使用 `bin\figos` 和 `bin\figos-board`。On Windows, use the `.cmd` launchers with backslashes.

## 开发与文档 / Development

| 入口 / Topic | 代码与说明 / Code and guides |
| --- | --- |
| 墨刻 / Ink Dial | [表盘绘制与交互 / Rendering and interaction](components/figos/sys/face.c) · [演示脚本 / Scenario](apps/weather/scenarios/ink.scn) |
| 翻译 / Translations | [TSV 词表 / Tables](tools/fonts/) · [生成工具 / Generator](tools/fonts/build-i18n.py) · [语言测试 / Tests](tools/host/test_i18n.py) |
| 地点 / Locations | [定位与手动输入 / Location picker](apps/weather/location.c) · [城市数据 / Cities](apps/weather/cities.h) |
| 应用 / Apps | [教程 / Tutorial](docs/tutorial.md) · [应用开发 / Writing apps](docs/apps.md) · [控件 / Components](docs/components.md) · [API](AGENTS.md) |
| 维护 / Maintenance | [恢复 / Recovery](docs/recovery.md) · [已知问题 / Known issues](docs/known-issues.md) · [贡献 / Contributing](CONTRIBUTING.md) · [安全 / Security](SECURITY.md) |

本版基于 figOS 0.1 开发预览版，暂不支持蓝牙、手机通知或 OTA 更新。除首张实机图外，本页截图均来自模拟器。

Based on the figOS 0.1 developer preview. Bluetooth, phone notifications and OTA updates are not available yet. All images except the first device capture are simulator screenshots.

## 许可与致谢 / License and credits

感谢 [The figOS Authors](https://github.com/lcoutodemos/figOS) 的开源工作。本分支新增简体中文界面、墨刻表盘和天气选址功能，并调整了默认应用。上游项目未参与本分支的发布或背书。

Thanks to [The figOS Authors](https://github.com/lcoutodemos/figOS). This fork adds Simplified Chinese, Ink Dial and weather location options, and changes the default app selection. It is not an official or endorsed release of the upstream project.

- [Apache License 2.0](LICENSE) · [第三方声明 / Third-party notices](NOTICE) · [商标 / Trademarks](TRADEMARKS.md) · [上游说明与致谢 / Upstream README and credits](https://github.com/lcoutodemos/figOS/blob/b82f0420d1c4a9c386278a0101a6349d3eb4d0fb/README.md)
- 中文字体 / Chinese font: [Noto Sans SC](https://github.com/google/fonts/tree/d50d12f162efc7bde4ce60f64b03949c56c9f317/ofl/notosanssc) · [SIL Open Font License 1.1](components/figos/assets/fonts/Noto-OFL.txt)
- 天气数据 / Weather data: [Open-Meteo](https://open-meteo.com/) · [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) · 免费接口限非商业用途 / Free API for non-commercial use.
