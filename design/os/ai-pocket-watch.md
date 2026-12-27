# figOS-CN 智能怀表：小智 AI 与 Muse 架构调研及首版原型方案

本文针对 **Waveshare ESP32-S3-Touch-AMOLED-1.75C**（32 MiB Flash、8 MiB Octal PSRAM，无表带怀表形态）调研将 **小智 AI** 与 **Meta Muse** 理念引入 **figOS-CN** 的可行架构，所有技术判断均基于 2026-12-27 核对的一手源码与文档。

## 核心结论

1. **不要合并三套完整固件。** `78/xiaozhi-esp32`、`meta/muse-gadget-sdk` 与 `figOS-CN` 分别基于不同的 UI 框架、运行时和依赖版本（小智和 Muse 使用 LVGL 9 与独立音频/网络栈，小智要求 ESP-IDF `>= 6.0.1`，而 figOS-CN 使用自绘渲染层并运行在 ESP-IDF `v5.5.2`）。强行合并不如保持 figOS-CN 为怀表底座。
2. **首版最可行的路线：在 figOS-CN 中做独立原生 App，直连自托管 `xinnan-tech/xiaozhi-esp32-server` 的 WebSocket PCM 手动模式。** 该服务端原生支持客户端在 `hello` 握手时协商 `format: "pcm"`，上行接收 16 kHz 16-bit 单声道裸 PCM，下行在 `config.yaml` 中将 `xiaozhi.audio_params.sample_rate` 设为 `16000` 即可直接输出 16 kHz 裸 PCM 帧。这意味着首版原型**无需在怀表端引入 Opus 编解码库、无需重采样、无需引入 ESP-SR 离线唤醒模型**。
3. **Muse 的理念可以借鉴，但代码和 WASM 应用不能直接复用。** `meta/muse-gadget-sdk` 虽已支持 1.75C 开发板，但其软件体系强依赖 `gadgets.muse.ai` 的 SDK Token 与云端 VM，且它的 WASM 应用接口（`gadget` 模块，基于 LVGL）与 figOS 的 WASM 接口（`figos` 模块，自绘原语，当前无麦克风和网络权限）完全不兼容。
4. **两个必须前置处理的本地约束：**
   - **回放能力**：figOS-CN 公开 SDK（`fig_audio.h`）只提供预置音效，底层 `audio_play()` 是阻塞写出的私有函数，应用层若要播报 AI 语音，需在 OS 层补一个有界缓冲、可取消的非阻塞 16 kHz PCM 播放接口。
   - **中文自由回答显示**：当前固件内 `FigSC.ttf` 是面向系统菜单裁剪的 **868 个码位（224,900 B）** 子集，任意中文对话会出现大量缺字（如「伞、帮、我、把、议、喝、怎、么、样、思、考」均不在字库内）。屏幕显示中文 AI 回答前，需要规划常用汉字字库扩容（需纳入 `ota_0` 剩余约 2.06 MiB 预算），或首版先以语音回复/英文字幕跑通链路。

---

## 一手资料核对总览

| 项目 | 核对版本（Commit SHA） | 开源许可 | 1.75C 官方支持 | ESP-IDF 要求 | 服务端/云端依赖 | UI 与动态应用模型 |
| --- | --- | --- | --- | --- | --- | --- |
| **figOS-CN**（本地底座） | `ae1fad05418446df0c679aabe445500618fcd410` | MIT（见 [LICENSE](../../LICENSE)） | **已实机验证**（当前运行 ELF `4482cb7df`） | `>= 5.5`（本地实装 `v5.5.2`，见 [idf_component.yml](../../components/figos/idf_component.yml#L2)） | 可完全离线；可选 HTTPS / Link 局域网主机 | 自绘渲染层 + 原生 C App；WASM 沙箱导入模块为 `figos`，当前无 mic/HTTP/Link |
| **小智客户端** `78/xiaozhi-esp32` | [`88ce5d2c`](https://github.com/78/xiaozhi-esp32/tree/88ce5d2c95828bed656b0767f795426400db3a97) | [MIT](https://github.com/78/xiaozhi-esp32/blob/88ce5d2c95828bed656b0767f795426400db3a97/LICENSE) | **已官方支持**（[Kconfig](https://github.com/78/xiaozhi-esp32/blob/88ce5d2c95828bed656b0767f795426400db3a97/main/Kconfig.projbuild#L592-L594)、[config.h](https://github.com/78/xiaozhi-esp32/blob/88ce5d2c95828bed656b0767f795426400db3a97/main/boards/waveshare/esp32-s3-touch-amoled-1.75/config.h#L19-L28)、[config.json](https://github.com/78/xiaozhi-esp32/blob/88ce5d2c95828bed656b0767f795426400db3a97/main/boards/waveshare/esp32-s3-touch-amoled-1.75/config.json#L15-L20)） | `>= 6.0.1`（[idf_component.yml](https://github.com/78/xiaozhi-esp32/blob/88ce5d2c95828bed656b0767f795426400db3a97/main/idf_component.yml#L171-L172)） | 支持官方后台或自托管 WebSocket/MQTT 服务端 | LVGL `~9.5.0`，C++ 固件，无 WASM 应用沙箱 |
| **小智第三方服务端** `xinnan-tech/xiaozhi-esp32-server` | [`7db100bf`](https://github.com/xinnan-tech/xiaozhi-esp32-server/tree/7db100bf0223836a3b00b8021cad7b8191ce0a0c) | [MIT](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/LICENSE) | 服务端与板型解耦，兼容小智 WebSocket 协议 | Python / Docker 服务端 | 可完全自托管于局域网电脑（ASR/LLM/TTS 可选本地或第三方 API） | 服务端程序，支持 `manual` 按住说话与 `pcm` 裸流模式 |
| **Meta Muse** `meta/muse-gadget-sdk` | [`e09d853c`](https://github.com/meta/muse-gadget-sdk/tree/e09d853cb949c707c443a98f8463cd83226885dc) | [Apache-2.0](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/LICENSE) | **已官方支持**（[sdkconfig](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/esp32/devices/sdkconfig.muse-waveshare-s3-175c#L15-L21)、[board 文件](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/esp32/components/muse/boards/board_waveshare_s3_175c.c#L19-L20)、[指南](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/esp32/devices/guides/muse-waveshare-s3-175c.md#L18-L46)） | `>= 5.5`（[idf_component.yml](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/esp32/components/muse/idf_component.yml#L16-L17)） | 需申请 `gadgets.muse.ai` SDK Token 并连接 Muse VM（[README](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/README.md#L43-L44)） | LVGL `9.6.0` + NimBLE；WASM 导入模块为 `gadget`（[gadget.h](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/esp32/components/muse_apps/sdk/gadget.h#L31)） |

---

## 小智协议与第三方服务端：为何优先对接 `xiaozhi-esp32-server`

### 1. 协议核心流程（手动按住说话模式）

依据小智官方协议文档（[docs/websocket.md](https://github.com/78/xiaozhi-esp32/blob/88ce5d2c95828bed656b0767f795426400db3a97/docs/websocket.md#L91-L121)、[L239-L248](https://github.com/78/xiaozhi-esp32/blob/88ce5d2c95828bed656b0767f795426400db3a97/docs/websocket.md#L239-L248)、[L388-L406](https://github.com/78/xiaozhi-esp32/blob/88ce5d2c95828bed656b0767f795426400db3a97/docs/websocket.md#L388-L406)）与客户端实现（[protocol.cc](https://github.com/78/xiaozhi-esp32/blob/88ce5d2c95828bed656b0767f795426400db3a97/main/protocols/protocol.cc#L93-L110)）：

1. **握手建连**：通过 WebSocket 连接 `ws://<局域网IP>:8000/xiaozhi/v1/`，握手请求头携带 `Protocol-Version`、`Device-Id`（MAC 地址）和 `Client-Id`（UUID）。`xiaozhi-esp32-server` 也允许在 URL 查询参数中传 `device-id`，且默认 `auth.enabled: false`（[websocket_server.py](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/core/websocket_server.py#L63-L104)）。
2. **`hello` 能力协商**：客户端发送 JSON `hello`，服务器回复含 `session_id` 与 `audio_params` 的 `welcome_msg`（[helloHandle.py](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/core/handle/helloHandle.py#L54-L83)）。
3. **开始与结束录音**：
   - 按住开始：`{"session_id":"...","type":"listen","state":"start","mode":"manual"}`，服务端清空旧音频缓冲并切换为 `manual` 模式（[listenMessageHandler.py](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/core/handle/textHandler/listenMessageHandler.py#L29-L38)）。
   - 发送音频二进制帧（Version 1 直接发送裸音频帧，无额外二进制头）。
   - 松手结束：`{"session_id":"...","type":"listen","state":"stop"}`，服务端置 `client_voice_stop = True` 并触发 ASR → LLM → TTS（[listenMessageHandler.py](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/core/handle/textHandler/listenMessageHandler.py#L39-L58)、[asr/base.py](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/core/providers/asr/base.py#L86-L101)）。
4. **接收回答与打断**：
   - 服务端依次下发 `{"type":"stt","text":"..."}`（用户转写）、`{"type":"tts","state":"start"}`、`{"type":"tts","state":"sentence_start","text":"..."}`（当前句字幕）、多帧下行音频二进制包，以及 `{"type":"tts","state":"stop"}`（[sendAudioHandle.py](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/core/handle/sendAudioHandle.py#L38-L56)、[L325-L355](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/core/handle/sendAudioHandle.py#L325-L355)）。
   - 客户端可通过 `{"type":"abort"}` 终止当前播报轮次（[abortHandle.py](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/core/handle/abortHandle.py#L9-L28)）。

### 2. 关键利好：第三方服务端支持 16 kHz 裸 PCM 双向直通

核对 `xinnan-tech/xiaozhi-esp32-server` 源码后，发现它已内置面向轻量客户端的 PCM 通道（并有单元测试覆盖 [test_hello_audio_params.py](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/tests/core/handle/test_hello_audio_params.py#L69-L116)）：

- **上行**：当 `hello` 中声明 `audio_params.format == "pcm"` 时，[connection.py](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/core/connection.py#L403-L429) 直接跳过 Opus 解码，把收到的二进制帧当作 **16 kHz s16le 单声道裸 PCM** 入队（单帧上限 32,000 B，约 1 秒；ASR 未就绪前总缓冲上限为 `15 * 32000` B 即约 15 秒）。
- **下行**：服务端把采样率配置作为唯一真源（[config.yaml](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/config.yaml#L94-L95) 默认 `24000`，明确可选 `8000/12000/16000/24000/48000`）。只需在服务端 `config.yaml` 将 `xiaozhi.audio_params.sample_rate` 改为 `16000`，[tts/base.py](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/core/providers/tts/base.py#L134-L158) 就会使用 [PcmFrameEncoder](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/core/utils/pcm_encoder_utils.py#L4-L28) 把 TTS 音频切成 **60 ms 定长 16 kHz 裸 PCM 帧**（每帧 `16000 × 0.06 × 2 = 1,920 B`）经 WebSocket 直发给设备。
- **带宽与复杂度权衡**：16 kHz 16-bit 单声道裸 PCM 码率为 256 kbps（32 KB/s），在局域网 Wi-Fi 下完全充裕，且能省下客户端引入 `esp_audio_codec`（Opus 编解码）和 `esp_audio_effects`（重采样）的 Flash/RAM 开销。若后续需要走公网弱网或对接小智官方云端，再按需切回 Opus。

### 3. 在 figOS-CN 上引入 WebSocket 客户端的注意事项

figOS-CN 当前 `dependencies.lock` 中没有 `esp_websocket_client`，需要从 ESP-IDF 官方组件库（`espressif/esp-protocols`）引入。依据官方组件文档（Context7 `/espressif/esp-protocols`，[esp_websocket_client.h](https://github.com/espressif/esp-protocols/blob/master/components/esp_websocket_client/include/esp_websocket_client.h) 与 [index.rst](https://github.com/espressif/esp-protocols/blob/master/docs/esp_websocket_client/en/index.rst)）：

- `WEBSOCKET_EVENT_DATA` 在帧长超过接收缓冲时会**分片多次回调**，接收 JSON 文本和 PCM 二进制帧时都必须结合 `payload_offset`、`data_len` 和 `payload_len` 处理重组或流式写入，不能假设一次回调就是一整条消息。
- 走公网 `wss://` 时若未提供 `cert_pem`（或未绑定证书包），默认跳过证书校验；因此首版只建议在家庭局域网使用 `ws://`，若上公网必须启用 TLS 证书校验与服务端鉴权。
- 隐私方面，`xiaozhi-esp32-server` 默认 `delete_audio: true`（[config.yaml](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/config.yaml#L59)），但默认日志会打印用户识别文本与大模型查询内容（[asr/base.py](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/core/providers/asr/base.py#L164-L174)、[connection.py](https://github.com/xinnan-tech/xiaozhi-esp32-server/blob/7db100bf0223836a3b00b8021cad7b8191ce0a0c/main/xiaozhi-server/core/connection.py#L1234)），自托管时如需静默隐私模式应调整服务端日志级别。

---

## Meta Muse 调研：可借鉴的设计与明确的不兼容点

1. **硬件同源性已核实**：`meta/muse-gadget-sdk` 确实原生支持 Waveshare ESP32-S3-Touch-AMOLED-1.75C（[sdkconfig.muse-waveshare-s3-175c](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/esp32/devices/sdkconfig.muse-waveshare-s3-175c#L15-L83)、[board_waveshare_s3_175c.c](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/esp32/components/muse/boards/board_waveshare_s3_175c.c#L19-L308)），且它的音频层同样采用 **16 kHz、20 ms（320 样本）分块**、ES7210 双麦 + ES8311 功放（[muse_audio.h](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/esp32/components/muse/muse_audio.h#L31-L32)）。figOS-CN 的 80 Hz 高通滤波注释中也直接参考了 Muse SDK。
2. **值得借鉴的三点怀表工程经验**：
   - **半双工默认 + 按住说话**：Muse 在 1.75C 指南（[muse-waveshare-s3-175c.md](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/esp32/devices/guides/muse-waveshare-s3-175c.md#L24-L46)）中默认半双工按住说话，只有在显式开启 `CONFIG_MUSE_VOICE_SOFTWARE_AEC` 时才引入 ESP-SR 软回声消除（[software-aec.md](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/esp32/docs/software-aec.md#L17-L28)）。怀表形态无须全双工打断，首版坚持半双工可以大幅降低内存与调试复杂度。
   - **大块分配优先走 PSRAM，保护内部 DMA 内存**：Muse 为 1.75C 将 `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` 收紧到 1024 B，并将 Wi-Fi/lwIP/大缓冲放到 PSRAM，避免内部 DMA RAM 被耗尽导致网络建连失败（[sdkconfig.muse-waveshare-s3-175c](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/esp32/devices/sdkconfig.muse-waveshare-s3-175c#L40-L83)）。
   - **轻交互定位**：围绕「拿出来按一下说话、听完或看一眼放回口袋」设计，不依赖抬腕亮屏。
3. **不能直接复用的原因**：
   - **WASM 应用完全不兼容**：Muse 的 Gadget Apps（[sdk/README.md](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/esp32/components/muse_apps/sdk/README.md#L17-L54)、[gadget.h](https://github.com/meta/muse-gadget-sdk/blob/e09d853cb949c707c443a98f8463cd83226885dc/esp32/components/muse_apps/sdk/gadget.h#L31)）导入 `gadget` 模块、调用 LVGL 控件并把会话和文件保存在 Muse VM；figOS 的可安装应用（[figos_app.h](../../tools/wasm/figos_app.h#L1-L44)）导入 `figos` 模块、使用 figOS 自绘原语且没有麦克风/网络接口。两者既不能直接安装，也无法靠薄适配层互通。
   - **生态锁定**：Muse 固件需要配对 `gadgets.muse.ai` 的 SDK Token 与 Muse VM，不符合用户自托管/可控 AI 后端的目标。

---

## figOS-CN 现有能力：先用独立原生 App 验证一问一答

**可以不改 OS 核心，先做「屏幕按住录音 → 松手上传 → 屏幕显示回答」；不能只靠现有公开 API 做「边录边传 → 流式语音回放」。** 前者需要能接收分片的新服务端或 Link 主机程序，或引入 WebSocket 客户端对接 `xiaozhi-esp32-server`。后者还缺录音中的音频帧、面向应用的非阻塞语音播放，以及目标协议所需的传输和编解码。以下是本地源码静态核对，不是新原型的实测结果。

这里的「独立」指单独的应用目录和 ID，不是免刷机插件。原生 C SDK 0.1 随固件编译，需在 [main/CMakeLists.txt](../../main/CMakeLists.txt#L2-L4) 声明组件并在 [main.c](../../main/main.c#L18-L31) 注册。无需接管 Notes 或替换表盘。可仿照 [Notes 的硬件声明](../../apps/notes/notes.c#L1322-L1327)，用 `.needs` 要求麦克风和触摸；语音必需时再要求扬声器。[启动时会过滤缺件的应用](../../components/figos/sys/os.c#L1034-L1045)。[当前 Wasm 导入表](../../components/figos/sys/wasm_apps.c#L299-L326) 没有麦克风、HTTP 或 Link；不能把 [原生 SDK](../../components/figos/include/figos.h#L35-L52) 的能力当成可安装应用的能力。

### 为什么用屏幕，不把说话绑在电源键上

| 输入 | 现有行为 | 对原型的影响 |
| --- | --- | --- |
| 屏幕中央 | `fig_screen_t.raw` 收到按下、移动和抬起。普通抬起和导航接管都会收到 `raw(false, …)`，后者有 `fig_nav_raw_cancel()` 标记。[抬起](../../components/figos/sys/nav.c#L623-L632) · [取消](../../components/figos/sys/nav.c#L650-L674) | 首次在说话区按下才启动；移动只更新状态；普通抬起且未取消才提交。不能把 `.press(false)` 当发送，拖动超过阈值时也会触发它。[触摸分派](../../components/figos/sys/nav.c#L723-L738) |
| 上键 PWR | 前台长按 **360 ms** 后先给屏幕 `top_hold`，再给 App `on_hold`；接收者才会收到 `FIG_HOLD_UP`。短按未处理通常回表盘，锁屏时第一按只唤醒。[分派](../../components/figos/sys/os.c#L282-L325) · [计时](../../components/figos/sys/os.c#L419-L432) | 不是全局快捷键。AXP2101 配置为物理按住 **10 秒**关机；[项目要求在 9 秒前停录](foundation.md#L213-L219)。即使 App 停录，手不松仍会到达硬件阈值。以[板级初始化](../../components/figos/core/board.c#L86-L97)为准，不采信 [board.h 旧注释](../../components/figos/core/board.h#L59-L63)所说运行后关闭保护。 |
| 下键 BOOT | 系统保留：单击松手后等 250 ms 再打开启动器，窗口内第二次按下锁屏，按住 500 ms 打开电源菜单。[按键定义](../../components/figos/sys/os.c#L237-L247) · [处理逻辑](../../components/figos/sys/os.c#L434-L452) | 不应重映射，也不能依赖下键松手结束录音。 |

建议复用 [TalkBar](../../components/figos/include/fig_talkbar.h#L23-L40) 显示电平、滑向 × 取消；它只处理显示和手势，不负责录音或发送。若横滑用于取消，注意[左缘返回仍归系统](../../components/figos/include/fig_nav.h#L63-L66)。锁屏时 OS **先取消触摸，再调 `on_lock`，最后才置锁屏标志**，因此抬起时只检查 `fig_locked()` 会漏掉取消。[锁屏顺序](../../components/figos/sys/os.c#L186-L198) · [通知、对话框和菜单接管](../../components/figos/sys/os.c#L658-L677)

### 从按下到松手：实际拿到什么音频

1. **先授权，再录音。** `FIG_PERM_MIC` 按应用 ID 存储，`ASK` 才弹窗；明确拒绝后引导去设置，划掉弹窗不记作拒绝。首次授权完成建议提示重新按住，不把授权手势延续成录音。[权限读写与撤销](../../components/figos/sys/perm.c#L38-L68) · [弹窗与启动条件](../../components/figos/sys/perm.c#L71-L118)
2. **只在前台占用麦克风。** `fig_mic_start` 要求已授权、栈顶属于本应用、未锁屏且没人录音。系统绘制绿色指示，失去前台会停止并丢弃。检查的是 App 而非具体页面：同一 App 内换页也要主动取消。`fig_mic_live()` 代表任一拥有者，不是本次录音成功的凭据。[所有权、失焦与指示](../../components/figos/sys/perm.c#L151-L195)
3. **按住期间只能读电平和时间。** [1.75C 板型](../../README.md#L46-L53)有双麦和扬声器。[音频层](../../components/figos/core/audio.c#L55-L60)使用 ES7210 输入、ES8311 输出，共用 [I²S 端口](../../components/figos/core/audio.c#L86-L99)。录音任务每次读双通道 16 位数据，取均值、做 80 Hz 高通，得到 **16 kHz 单声道有符号 16 位 PCM**。[每块 320 个样本](../../components/figos/core/audio.c#L20-L25)即 20 ms、640 B；这是[内部读取粒度](../../components/figos/core/audio.c#L193-L217)，不是应用回调或网络帧长。
4. **松手取整段。** `fig_mic_stop` 返回样本数和借用的 PSRAM 指针，仅在下一次录音开始前有效；异步发送前须复制或编码到自有缓冲。空指针、零样本、取消均不发。[公开接口](../../components/figos/include/fig_perm.h#L18-L42) · [底层停录](../../components/figos/core/audio.c#L287-L306)。后者会等待录音任务，超时参数为 500 ms，不是每次固定耗时；松手延迟应包含这一步。
5. **静音判定发生在停录后。** 少于 300 ms 直接丢弃；其余按 20 ms 帧统计，至少 10 帧达到噪声底加 12 dB 且不低于 −45 dBFS 才通过。分配分析缓冲失败时默认保留。它不能替代松手结束，也不保证识别短促中文词。[VAD 实现](../../components/figos/sys/perm.c#L120-L159)

**30 秒是保存容量，不是自动关麦计时器。** [录音循环](../../components/figos/core/audio.c#L198-L217)写满后仍读麦，只是不再追加；`fig_mic_seconds()` 按经过时间计算。应主动限时停录并提示，不能无限等松手；[Notes 快速笔记](../../apps/notes/notes.c#L1277-L1282)在上限前 0.5 秒收起。对「松手才发」的原型，超限应有明确的取消或确认状态，不沿用笔记的自动保存语义。

### Notes 已经验证了什么，不能直接复用什么

- **快速笔记**：展开录、收起保存；通过语音判定后编码成 IMA ADPCM WAV，以 `note/voice` 文件进入无过期时间的持久队列。[开关录音](../../apps/notes/notes.c#L396-L435) · [编码与入队](../../apps/notes/notes.c#L342-L378)。这适合备忘，不宜把过时的语音问题在电脑重新上线时自动发出。
- **编辑器听写**：先[停录并排除取消、静音](../../apps/notes/notes.c#L932-L942)，才编码整段。主机在线且声明 `notes.dictate.live` 时，以 `note/dictate/audio` 每次最多 3,900 B 加编号和偏移发送，遇忙后续帧继续；最后请求 `note/dictate/live`。失败可回退到有效期 3,600 秒的 `note/dictate` 文件。[分包与能力判断](../../apps/notes/notes.c#L831-L887) · [文件回退](../../apps/notes/notes.c#L788-L817)。这里的 **live 是松手后不等设备落盘，不是边录边传**。
- **主机端**：[Notes Host](../../link/examples/notes/notes-host.ts#L592-L619)检查可编辑笔记 ID、拼包、临时写 WAV、转写后删除文件并返回文字。它不是通用问答服务。可借鉴分包、完整性检查和[按请求 ID 丢弃迟到结果](../../apps/notes/notes.c#L1194-L1208)，但新 App 应单独授权、定义自己的请求和响应，不复用笔记上下文，也不要照搬记录转写正文的日志。

仓库有一组[历史实测](performance.md#L314-L326)：经 Wi-Fi 到 Mac，注入约 3 秒的固定录音，10 次松手至听写文字返回中位数 391 ms、最慢 742 ms。它没有测真实拾音，也没有模型问答或语音合成，不能当作本原型响应时间。

### 上传和回放的边界

| 路径 | 源码约束 | 适用范围 |
| --- | --- | --- |
| `fig_http_request` | 可 POST 二进制，单请求体 **16 KiB**，[串行执行，最多再等 4 个](../../components/figos/include/fig_http.h#L13-L16)；响应整段缓存，64 KiB 含末尾 NUL，完成后交给帧循环。取消不保证远端未处理。[请求接口](../../components/figos/include/fig_http.h#L47-L70) · [响应收集](../../components/figos/core/http.c#L25-L26)及[长度检查](../../components/figos/core/http.c#L57-L73) · [回调释放](../../components/figos/core/http.c#L228-L240) | 短文本或自建 HTTPS 分片接口。裸 PCM 一次最多 0.512 秒；一般语句需要多次请求、服务端重组和提交。它不是 WebSocket 音频通道。 |
| Link 在线消息 | 需配对、逐应用授权、主机在线。[消息或请求体上限 4,000 B](../../components/figos/include/fig_link.h#L23-L25)；传输忙返回 `FIG_ERR_BUSY`；每 App 最多 4 个在途请求，超时上限 60 秒。[注册与授权](../../components/figos/include/fig_link.h#L70-L86) · [发送与请求](../../components/figos/link/link.c#L559-L596) · [超时语义](../../components/figos/include/fig_link.h#L162-L176) | 有常在线局域网主机时，最接近 Notes 验证过的路径。可松手后按轮次、偏移分包，主机收齐后调用服务，返回短文本；掉线或超时不自动重放。 |
| Link 持久文件 | 设备发文件上限 512 KiB，App 发件箱默认 64 KiB、最多 1 MiB，另计[元数据及分块开销](../../components/figos/link/lk_queue.c#L218-L228)。**设备拒收主机发来的持久文件**。[规范](../../link/SPEC.md#L299-L301) · [接收实现](../../components/figos/link/lk_queue.c#L535-L555) | 可以异步上传语音备忘，不能反向直接推送一份 TTS 文件让手表播放。普通在线消息分包下行仍需另做接收与播放。 |
| **新增 `esp_websocket_client`（推荐）** | 独立后台任务维持 WebSocket 长连接，按需切片发送 16 kHz PCM（如每帧 1,920 B / 60 ms），接收 JSON 字幕与 16 kHz PCM 音频流。 | 直接兼容 `xinnan-tech/xiaozhi-esp32-server`，免自建中间网关，支持流式语音回复。 |

容量可从[Notes 编码器](../../apps/notes/adpcm.c#L6-L19)直接算出：`n` 个样本的 WAV 为 `60 + 256 × ceil(n / 505)` 字节。精确 2 秒已是 **16,444 B**，比 HTTP 请求体上限多 60 B；5 秒为 40,764 B，30 秒为 243,516 B。它是 [WAV 格式码 0x11](../../apps/notes/adpcm.c#L40-L49)，不是 Opus；若目标服务要求另一种编码，需要转换，不能只换格式标记。

**扬声器能响，不代表应用能播语音。** [公开 `fig_audio.h`](../../components/figos/include/fig_audio.h#L8-L16) 只给预置音效。[私有 `audio_play`](../../components/figos/core/audio.h#L5-L17) 接收 16 kHz 单声道 PCM，把同一样本复制到双通道并[阻塞写出](../../components/figos/core/audio.c#L310-L325)。不能在界面帧循环里直接调用。若必须播报，应先明确谁解码、把非 16 kHz 回答重采样到 16 kHz，再由系统提供可取消、有界缓冲的异步播放；第一版可先避免同时录放。要求按住即上行时，同样需要受权限控制的分帧采集接口。上述不是当前 SDK 已有功能。[公开与私有目录](../../components/figos/CMakeLists.txt#L20-L23) · [应用禁止阻塞和自建任务](../../AGENTS.md#L141-L144)

### 内存、Flash 与中文显示基线

- **当前实机空闲基线（ELF `4482cb7df`，9 个 App，无 AI 负载）**：来自本地串口记录 `.figos/board/serial.log` 最近一次启动后的 25 条采样：
  - 内部 RAM 空闲 `124,707–126,123 B`，最低水位 `122,571–122,867 B`（远高于 [30 KiB 告警线](../../components/figos/sys/os.c#L471-L472)）
  - 最大 DMA 连续块 `63,488 B`
  - PSRAM 空闲：启动时 `3,996 KiB`，稳定运行后 `2,830–3,307 KiB`
  - 主循环栈剩余 `7,532–7,644 B`
- **8 MiB PSRAM 不是可用堆。** [默认配置](../../sdkconfig.defaults#L1-L15)使用 80 MHz 八线 PSRAM，指令、[Wi-Fi 和 TLS](../../sdkconfig.defaults#L32-L40)也占用它。音频初始化已[预分配录音区和工作缓冲](../../components/figos/core/audio.c#L225-L251)，光录音区就是 `16,000 × 2 × 30 = 960,000 B`；不要再预留同样大小的应用静态数组。项目限制单 App 静态 RAM ≤ 8 KiB、内部堆增长 ≤ 16 KiB；[模拟器预算](../../AGENTS.md#L1145-L1150)不是当前板上余量。
- **32 MiB Flash 不是单个固件容量。** [分区表](../../partitions.csv#L15-L28)中 A/B 固件槽各 6 MiB（6,291,456 B），不能相加；`storage` 为 9.625 MiB，Link 的 `figstore` 独立占 2 MiB。当前已构建的 `build/figos.bin` 为 4,133,040 B，距单槽上限剩余 **2,158,416 B（约 2.06 MiB，34%）**。[应用存储默认配额 256 KiB，单值上限 3,968 B](../../components/figos/include/fig_store.h#L20-L34)，不适合当音频队列。[开发板安全策略](foundation.md#L49-L52)不假设 Flash 加密；默认不持久化语音，不把长期服务密钥编入固件。
- **中文字库缺字现状**：经 `fc-query` 检查 `components/figos/assets/fonts/FigSC.ttf`，当前包含 **868 个码位（224,900 B）**，仅覆盖系统界面词条。测试日常中文句子（如「明天出门记得带伞」「今天天气怎么样」「正在思考」）分别缺失「伞」「怎、么、样」「思、考」。因此，若要屏幕显示完整中文 AI 回答，后续需引入常用汉字子集（或将完整字库放入分区表预留的 `assets_0`/`assets_1` 4 MiB 资源分区，目前尚未启用）。

---

## 推荐的首个低风险可测实验

遵循「先跑通最小闭环、不改分区表、不破坏现有表盘与 Wi-Fi、分步加复杂度」原则，建议分三个里程碑推进，**先从 M0 + M1 开始**：

### M0：本机自托管服务端独立验证（不改怀表固件）
- **做法**：在局域网电脑部署 `xinnan-tech/xiaozhi-esp32-server` 最简版，将 `config.yaml` 中 `xiaozhi.audio_params.sample_rate` 设为 `16000`，保持 `delete_audio: true`。
- **验证**：用电脑端 Python 脚本模拟一次完整握手（`hello` 声明 `format: "pcm"` → `listen start (manual)` → 发送 16 kHz PCM 测试语音 → `listen stop`），确认收到 `stt` 文本、`tts sentence_start` 文本和 16 kHz 裸 PCM 音频流。
- **成本与回滚**：零固件改动，随时关闭容器或进程。

### M1：figOS-CN 独立原生 App「AI 语音」（按住说话 → 语音回复，最小 OS 改动）
- **前端交互**：
  - 独立原生 App（注册在 `main/main.c`，`.needs = FIG_HW_TOUCH | FIG_HW_MIC | FIG_HW_SPEAKER`），不替换「墨刻」表盘，不接管 Notes。
  - 使用屏幕中央按住说话（复用 `TalkBar` 电平与滑动取消，单次上限设 10–15 秒，避免误触电源键 10 秒硬件关机），状态文案全部用当前 868 字库已有的中文（如「正在录音」「正在播放」「取消」「发送」等）。
- **底层最小增量**：
  1. 在 `components/figos/` 中增加受控的 WebSocket 语音客户端封装（基于 `espressif/esp_websocket_client`，所有大缓冲放 PSRAM，仅支持局域网 `ws://` 配置，不把 API 密钥编进固件）。
  2. 在 `audio.c` 之上暴露一个**有界 PSRAM 环形缓冲、可取消的非阻塞 16 kHz 单声道播放接口**，供播放服务端下发的 16 kHz 裸 PCM 帧，播放期间禁止同时开启录音（半双工）。
- **验收标准**：
  - 仅烧录 `ota_0`，不碰 NVS、Wi-Fi 与整片备份；`build/figos.bin` 保持在 6 MiB 槽位内并留足余量。
  - 真机连续完成 10 轮真实中文短句问答（含一次滑向 × 取消、一次播报中打断/退出、一次断网容错），分别记录：松手到收完 `stt` 耗时、松手到首音播放耗时、内部 RAM 最低水位（须高于 30 KiB 告警线）、最大 DMA 块与 PSRAM 余量。

### M2：字幕与体验增强（M1 验证通过后再做）
- 评估扩容 `FigSC.ttf` 至常用 3,000–3,500 简体汉字（核算 `ota_0` 增量或启用 `assets_0` 分区），以在屏幕上完整显示 `stt` 与 `sentence_start` 中文字幕。
- 按需评估是否把「松手后分片上传」升级为「按住期间边录边传」以压低首字延迟，以及是否需要公网 `wss://` + Opus 压缩。

---

## 研究边界与待补项

- 本报告全部结论来自源码、文档和既有串口基线的静态核对，**未在本阶段修改固件代码、未执行编译烧录、未进行实机网络联调**。
- Waveshare 1.75C 官方 Wiki 文档因网络访问受限尚未核对；若后续涉及按键硬件中断、功放功耗或电池曲线精调，需基于用户提供的官方资料副本复核。
