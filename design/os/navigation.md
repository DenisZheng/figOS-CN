# figOS-CN 导航集成调研

**建议把怀表做成手机的导航副屏。** 在 figOS-CN 中新增独立的原生「导航」App，手机负责定位和算路，怀表经低功耗蓝牙（BLE）接收提示，先显示「前方 300 米右转」、剩余里程和预计到达时间。这样不必移植整套地图引擎，也不用换掉墨刻表盘、任务灯或小智。

## 手机端与固件的边界

调研版本：[nongxl/esp32_Navigation `aec29ec`](https://github.com/nongxl/esp32_Navigation/tree/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9)。

- **手机**：使用项目的[配套 App](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/README.md#L74-L96)发送导航数据，单独打开普通高德地图不会建立这条连接。如果使用高德，需为 [iOS 安装包](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/docs/INSTALL-IOS.md#L7-L16)签名并按实际 Bundle ID 申请 iOS Key，或按 [Android 安装包的包名和证书](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/android/standard/README.md#L15-L17)申请 Android Key。作者[尚未对当前 iOS 端和微雪版做实机路测](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/README.md#L25-L26)。
- **固件**：对方的[微雪 1.75 配置](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/platformio.ini#L43-L59)是 Arduino 工程，不能据此认定适配 1.75C。[对方分区表](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/firmware/partitions_16M.csv#L1-L7)的应用起点 `0x10000` 落在 [figOS 的 `otadata` 区域](../../partitions.csv#L5-L18)，直接按它的地址写入会破坏启动数据。保留 figOS 的屏幕驱动、分区和系统设置。
- **授权**：对方[许可](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/LICENSE.md)允许个人非商业自用，免费分享有保留条款、版权、来源和标注修改等要求，商用需书面许可。建议独立编写接收端和界面，不把对方代码、素材或安装包并入 figOS 的 [Apache-2.0](../../LICENSE) 发布包。

## figOS 侧：已能接收 iPhone 通知，还缺导航数据通道

[Waveshare 1.75C](../../CMakeLists.txt#L5-L19) 从 `99e94bb` 起支持 [iPhone 通知](../../README.md#系统蓝牙与-iphone-通知)。通知服务只识别来电和应用类型，不请求通知正文，无法直接提供路口、距离和转向。下文的资源对照以接入通知前的 `7a06a91` 为基线；后续实测见 [NimBLE 与 Wi-Fi 共存记录](ble-memory.md)。

- **显示与定位**：[ESP32-S3R8、466 × 466 圆形 AMOLED 触屏、QMI8658 IMU](../../tools/figos/profiles/waveshare-amoled-1.75c.json#L11-L18)。板上没有 GPS；[`fig_place_get`](../../components/figos/include/fig_place.h#L1-L19) 读取的是预设城市或手填坐标，实时位置或转向指令要由外部提供。
- **通信**：[硬件有 Wi-Fi 4 和 BLE 5](../../tools/figos/profiles/waveshare-amoled-1.75c.json#L41)，[固件已编入 NimBLE](../../sdkconfig.defaults.bluetooth)，系统蓝牙和 iPhone 通知默认关闭。[公开 SDK](../../components/figos/include/figos.h#L35-L50) 没有 BLE GATT 接口，导航数据接收需要系统侧支持。现有 Wi-Fi 能力是[异步 HTTP(S) 客户端](../../components/figos/include/fig_http.h#L47-L68)和 [figOS Link](../../components/figos/include/fig_link.h#L1-L24)；后者可收局域网消息，但对端须实现 Link、配对并获应用授权，单条消息体上限 4,000 B。

### 固件空间与运行时内存分开核算

| 资源 | 边界 |
| --- | --- |
| Flash | 32 MiB 中[两个固件槽各 6 MiB](../../partitions.csv#L15-L18)，不能相加。`7a06a91` 关闭蓝牙时实测 4,495,840 B，单槽余 1,795,616 B（约 1.71 MiB）。 |
| 外部 PSRAM | [标称 8 MiB](../../tools/figos/profiles/waveshare-amoled-1.75c.json#L11)，[双帧缓冲](../../components/figos/core/gfx.c#L393-L398)已占 `2 × 466 × 466 × 3` B；[指令](../../sdkconfig.defaults#L14-L15)、[Wi-Fi 和 TLS](../../sdkconfig.defaults#L32-L40) 也使用这个空间。 |
| 内部 RAM | [标称 512 KiB](../../tools/figos/profiles/waveshare-amoled-1.75c.json#L11)，[屏幕 DMA 缓冲](../../components/figos/core/gfx.c#L395-L398)在内部连续分配。新增通信栈后需实测[内部堆最低水位、最大 DMA 连续块和 PSRAM 余量](../../components/figos/sys/os.c#L1163-L1173)；[30 KiB](../../components/figos/sys/os.c#L500-L501) 是告警线，不是可用预算。 |

### 方案：导航与通知共用一套 NimBLE

[上游 Link 草案](../../link/SPEC.md#L124-L125)给 BLE 预留了传输编号 `3`，[实现状态](../../link/README.md#L171-L175)仍是待开发。这个编号不规定手机通知或导航消息的格式。

- **手机推送数据**：建议新增导航专用 GATT 服务，供 iOS 或 Android 配套 App 写入导航指令。[现有配置](../../sdkconfig.defaults.bluetooth#L3-L16)只允许一条连接和一个绑定，不能假定两部手机可同时接入。如果要转发其他应用的通知，Android 端可在用户授权后使用 [NotificationListenerService](https://developer.android.com/reference/android/service/notification/NotificationListenerService)。
- **怀表读取 iPhone 通知**：[现有 GATT 客户端](../../components/figos/core/iphone.c)负责订阅苹果 ANCS 服务，不需要配套 App。应保留[只请求应用标识](../../components/figos/core/ancs_filter.c)的做法，导航指令由配套 App 单独发送。

### 资源对照试验

使用 Waveshare 1.75C、ESP-IDF `v5.5.2`，保留各版本原有应用与锁定依赖。在独立副本运行 `idf.py build`，读取镜像字节数和 `python -m esp_idf_size --archives build/figos.map` 的静态 D/IRAM。双角色组同时链接 [bleprph](https://github.com/espressif/esp-idf/tree/v5.5.2/examples/bluetooth/nimble/bleprph) 和 [ble_ancs](https://github.com/espressif/esp-idf/tree/v5.5.2/examples/bluetooth/nimble/ble_ancs)，启用 GATT 服务端和客户端、外部主机内存、Wi-Fi 共存，一次连接一部手机。通过链接选项保留两个示例入口，不调用它们。以下是代码占用，不是蓝牙启动、配对或导航联调结果。

| 版本与配置 | 固件大小 | 单槽剩余 | 静态 D/IRAM | 比本版关闭蓝牙多占 |
| --- | ---: | ---: | ---: | ---: |
| 上游 `b82f042` 关闭 | 3,945,808 B | 2.24 MiB | 165,103 B | 0 |
| 上游双角色 | 4,181,232 B | 2.01 MiB | 197,599 B | 31.73 KiB |
| CN `7a06a91` 关闭 | 4,495,840 B | 1.71 MiB | 161,471 B | 0 |
| CN 仅外设示例（前次试验） | 4,709,184 B | 1.51 MiB | 192,475 B | 30.28 KiB |
| CN 双角色 | 4,731,600 B | 1.49 MiB | 193,967 B | 31.73 KiB |
| CN 双角色，控制器代码移出内部指令 RAM | 4,852,512 B | 1.37 MiB | 177,167 B | 15.33 KiB |

**优先使用默认控制器配置。** 对比 CN 双角色，单独开启 [`CONFIG_BT_CTRL_RUN_IN_FLASH_ONLY`](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32s3/api-reference/kconfig-reference.html#config-bt-ctrl-run-in-flash-only) 能省 16.41 KiB 静态内部内存，代价是镜像增加 118.08 KiB，且擦写 Flash 时可能影响蓝牙。由于 figOS [启动时把指令搬到 PSRAM](../../sdkconfig.defaults#L14-L15)，CN 的指令映射从关闭蓝牙时的 27 页增至默认双角色的 30 页、省内部内存版的 32 页（每页 64 KiB）。还需给协议栈的动态分配留空间。

[上游记录](../../docs/known-issues.md#L14-L15)的 Wi-Fi 在线余量约 30 KB，和新增静态开销接近。它说明内部内存值得优先验证，不能据此认定上游延期的原因。CN 原固件 `637901642` 的 46 条历史采样覆盖 4 次小智对话完成记录，内部堆最低水位为 104,291 B，PSRAM 采样最低余量为 807 KiB。两版都按 `MALLOC_CAP_INTERNAL` 统计，各自保留的 [64 KiB 内部专用内存池](../../sdkconfig.defaults#L32-L36)也计入总量，不能视为普通分配都能用的连续空间。两版关闭蓝牙时的静态 D/IRAM 仅相差 3,632 B，不能用它解释历史记录的全部差异。

### 真机：Wi-Fi 在线、锁屏、单次不可连接广播

测试版保留 11 个应用，使用一套启用 GATT 客户端和服务端的 NimBLE，关闭蓝牙配对持久化。它只运行蓝牙基础服务，没有运行 ANCS 订阅或 Android 通知转发。镜像为 4,693,760 B，静态 D/IRAM 为 187,775 B，比上表 CN 双示例少 6,192 B。两份镜像的运行成本不能直接等同。

同一测试版先测初始化前，再启动协议栈并等到同步，最后以临时随机地址广播 30 秒。下表单位为字节。最后一行取广播活动时各项采样的最低值。

| 阶段 | 内部堆空闲 | 内部堆历史最低 | 普通内部堆空闲 | 普通内部最大连续块 | DMA 最大连续块 | PSRAM 空闲 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 初始化前 | 97,659 | 95,615 | 32,928 | 24,576 | 63,488 | 2,807,048 |
| 同步完成 | 62,927 | 62,871 | 7,780 | 7,680 | 53,248 | 2,784,688 |
| 广播期间 | 62,911 | 62,699 | 7,764 | 7,680 | 53,248 | 2,784,688 |

- **共存**：35 次采样 Wi-Fi 均在线，[获取 IP 的累计次数](../../components/figos/core/net.c#L188-L194)保持为 1。广播开始后第 29.228 秒仍在广播，第 30.229 秒首次观察到自动结束，无重启或内存告警。
- **内存**：启动并同步时，内部堆空闲减少 34,732 B；从同步到广播又减少 16 B。内部堆最低水位约 61.2 KiB，普通内部堆只剩 7.6 KiB，能一次申请的最大普通内部块为 7.5 KiB。前者按 `MALLOC_CAP_INTERNAL` 汇总，后者额外要求 `MALLOC_CAP_DEFAULT`。两者不能相加，后者也不是整机的全部可用内存。大块普通分配可以走 [PSRAM](../../sdkconfig.defaults#L32-L40)。
- **部署**：试验后恢复原应用，完整 6 MiB `ota_0` 校验一致，墨刻、Wi-Fi 和 Link 配对保留。建议先保留全部应用，分别验证 iPhone 和 Android 真连接、断线重连及小智语音和 Link 负载，再决定是否常驻。

### 删除游戏能省多少

游戏的 Flash 和静态内部内存读自原固件的 `python -m esp_idf_size --archives build/figos.map`，仅计各自归档，不等于移除后整包缩小量。外部内存按 ELF 调试信息中结构体大小和申请数量计算，不含分配器开销。

| 游戏 | Flash | 静态内部内存 | 主要外部内存分配 |
| --- | ---: | ---: | --- |
| [轨道](../../apps/orbit/orbit.c#L182-L186) | 32.38 KiB | 291 B | 首次开局申请 3,600 × 36 B（126.56 KiB）运动记录，退出后保留 |
| [重力迷宫](../../apps/tiltmaze/tiltmaze.c#L608-L610) | 29.46 KiB | 387 B | 启动时申请 27,644 B |
| [2048](../../apps/tiles/tiles.c#L441-L444) | 15.33 KiB | 421 B | 启动时申请 32 × 40 B |

建议保留全部游戏。若外部内存实测不足，优先按需启用轨道的[调试记录](../../apps/orbit/orbit.c#L604-L618)；若不足的是内部内存，先收紧蓝牙缓冲和同时运行的任务，三款游戏的静态内部内存合计仅 1,099 B。

### 原生页面与常亮

- 原生 C App 随固件[编译](../../main/CMakeLists.txt#L2-L4)并[注册](../../main/main.c#L20-L34)。可仿照[任务灯](../../apps/agentlamp/agentlamp.c#L344-L360)用 `fig_nav_push` 打开 `fig_screen_t`，在 `.draw` 中[绘制箭头和路线](../../components/figos/include/fig_gfx.h#L53-L58)，不用替换表盘。[Wasm 导入表](../../components/figos/sys/wasm_apps.c#L299-L326)没有 HTTP、Link 或 BLE。中文路名也有缺字风险：[字库按界面译文裁剪](../../tools/fonts/build-i18n.py#L74-L81)，`fc-query` 核对[当前 FigSC.ttf](../../components/figos/assets/fonts/FigSC.ttf)缺「导、航、米、街」。
- 建议仅在导航页处于前台且行程进行中逐帧请求 `fig_screen_keep_on`。距上次触摸或按键 **600 秒**后，系统[恢复普通熄屏计时](../../components/figos/sys/os.c#L384-L405)（[默认 15 秒](../../components/figos/sys/os.c#L344-L361)），不是永久常亮。[`fig_screen_keep_until_ack`](../../components/figos/include/figos.h#L171-L177)用于等待用户确认结果，手动锁屏仍有效。[唤醒会回到表盘](../../components/figos/sys/os.c#L225-L230)，不能假设导航页自动恢复。

## 最小验证顺序

1. **分别连接两种手机**。使用 ESP-IDF 自带的 [NimBLE](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32s3/api-reference/bluetooth/index.html) 实现外设端。兼容[原服务的写入、通知和加密配对](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/firmware/boards/175/MotoNav/esp32Nav.ino#L456-L497)，配对成功后再发[确认消息](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/android/standard/app/src/main/java/com/example/motonav/BleSession.java#L36-L37)。分别验证 [Android 端通道就绪](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/android/standard/app/src/main/java/com/example/motonav/BleLink.kt#L396-L416)和 [iOS 端服务发现与确认](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/ios/MotoNav/BleLink.swift#L448-L500)。先关闭[小地图传输](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/ios/MotoNav/MapFeeder.swift#L90-L163)，验证能持续收到 [iPhone 发出的转向和行程信息](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/ios/MotoNav/NaviBridge.swift#L482-L606)，锁屏后仍更新、断开后能重连。
2. **先做箭头，再做路名和地图**。[方向和路口距离](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/android/standard/app/src/main/java/com/example/motonav/NaviBridge.kt#L492-L504)与[剩余里程、预计到达时间](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/android/standard/app/src/main/java/com/example/motonav/NaviBridge.kt#L571-L579)可单独解析。断连、数据超时、重算和结束时隐藏过期箭头。只接受导航类消息，忽略[改屏幕参数并重启的命令](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/firmware/boards/175/MotoNav/BleManager.h#L191-L200)。第二步接收手机渲染的[中文路名图片](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/android/standard/app/src/main/java/com/example/motonav/NaviBridge.kt#L545-L558)，避免把所有地名塞进字库。最后再评估[路线与地图分块传输](https://github.com/nongxl/esp32_Navigation/blob/aec29ec2f6c0940f7f07ebd0a14b19961b9b66f9/android/standard/app/src/main/java/com/example/motonav/MapFeeder.kt#L828-L885)。
3. **测对原有功能的影响**。先检查加入导航服务后固件能否装进单槽，再测真实 RAM 余量。ESP32-S3 [支持 Wi-Fi 客户端与 BLE 同时连接，但共用射频](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32s3/api-guides/coexist.html)。在导航连接期间分别切到小智对话、任务灯接收 Link 更新，再返回导航，检查是否丢失转向提示、音频卡顿、内存告警或配对丢失。另测手机锁屏、怀表手动锁屏和超过 10 分钟无操作三种情况。
