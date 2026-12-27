# 任务灯（Agent Lamp）

电脑端把多个 Agent 的会话状态合成一盏灯，通过 figOS Link 发给怀表。怀表端是[原生应用](../../../apps/agentlamp/agentlamp.c)，需要包含「任务灯」的固件。电脑使用 Python 3.10 或更高版本和仓库自带的 [figlink](../../py/)，不需要额外安装 Python 包。

| 优先级 | 锅里的画面 | 含义和操作 |
| --- | --- | --- |
| 1 | 锅铲托起煎蛋，问号浮动，黄柄上显示电脑 | 等待回答或审批。请回电脑处理，点表不会授权。 |
| 2 | 煎蛋焦黑冒烟，橙红锅柄闪烁 | 出错。点屏确认当前提醒。 |
| 3 | 煎蛋滑动、油泡破开，红柄上显示沙漏 | 运行中。锅内显示耗时，Agent 名称旁的 `+N` 表示另有 N 个活跃会话。 |
| 4 | 煎蛋撒上葱花，星光闪烁，绿柄上显示对勾 | 已完成。点屏确认当前结果；多个结果逐个确认。 |
| 5 | 空锅 | 已连接，无任务，按系统设置自动息屏。 |

保持「任务灯」在前台。绿色锅柄在连接正常、没有更高优先级状态时常亮，手动锁屏、离开页面或断线会结束常亮。其他活动状态遵循系统的 10 分钟亮屏上限。电脑端按会话保存状态，新任务替换同一会话的旧结果。运行中默认 10 分钟无事件即过期，等待、错误和子任务默认 30 分钟；完成结果不会超时。状态只在服务内存中保存，退出服务会清空。长任务可用同一会话定期上报 `working`。

## 连接怀表

让电脑和怀表连到同一局域网。Linux 需在 `setup`、`pair`、`serve` 前分别加 `--key-store file`，使用权限为 0600 的本地文件；macOS 和 Windows 默认用系统密钥存储。

**一键引导（推荐）**：在 macOS 访达中直接双击 `link/examples/agent-lamp/run-agent-lamp.command`，或在终端运行：

```bash
cd link/examples/agent-lamp
python3 agent_lamp.py setup
```

`setup` 会自动完成：检查是否已配对（未配对时引导配对）、按需为已检测到的本机 Agent 安装 Hook、并在当前终端前台启动服务（不注册开机自启，按 `Ctrl+C` 或关闭窗口即停止）。

**分步手动运行**：

1. 怀表打开「设置 › 已连接的设备 › 配对」。电脑运行：
   ```bash
   cd link/examples/agent-lamp
   python3 agent_lamp.py pair
   ```
   在电脑输入怀表显示的配对码，在怀表打开「任务灯」的权限开关并允许连接。发现失败时可以传入怀表显示的地址：`python3 agent_lamp.py pair HOST:PORT`。
2. 在电脑启动服务，保持终端运行，再在怀表打开「任务灯」：
   ```bash
   python3 agent_lamp.py serve
   ```
3. 另开终端，进入同一目录，先手动验证：
   ```bash
   python3 agent_lamp.py status
   python3 agent_lamp.py report working --agent WorkBuddy --session demo
   python3 agent_lamp.py report waiting --agent WorkBuddy --session demo
   python3 agent_lamp.py report done --agent WorkBuddy --session demo
   ```
   看到绿色锅柄后点屏，再运行 `status`，单会话应回到 `idle`。服务的 HTTP 接口只监听 `127.0.0.1:18765`；自定义端口时请给服务和 Agent 进程设置相同的 `FIGOS_AGENT_LAMP_PORT`。局域网连接由 figOS Link 负责，不要对外开放 HTTP 端口。

## 接入 Agent

- **pi**：扩展使用 `ui_prompt_start`、`ui_prompt_end` 和 `agent_settled`，需要提供这些事件的版本。最后一次自动重试结束后才报完成。
- **Claude Code、Codex、Cursor**：提供 Hook 配置生成器，事件覆盖范围取决于客户端版本。Claude Code 和 Codex 使用 `PermissionRequest` 提醒审批。安装后按照客户端提示确认信任并重新加载。实际联调前先用 `report` 检查设备链路。
- **WorkBuddy 或其他工具**：使用 [Skill](skill/SKILL.md) 或命令行主动上报。不同会话使用不同的 `--session`，同一会话开始和结束的 ID 要一致。Skill 需要能执行本机命令，不会自行订阅生命周期。

只安装需要的适配器，先预览再写入。将 `pi` 替换为 `claude`、`codex`、`cursor` 或 `auto`（按配置目录检测）：

```bash
python3 agent_lamp.py install-hooks --agent pi --dry-run
python3 agent_lamp.py install-hooks --agent pi
python3 agent_lamp.py uninstall-hooks --agent pi
```

安装器会在首次改动已有配置前保留 `.agent-lamp.bak`，遇到同名的非本工具 pi 扩展会停止。JSON Hook 使用仓库内脚本的绝对路径，移动仓库后需重新安装。不要在标题、会话名或上报内容中放入密钥或私密代码。

## 验证与参考

从仓库根目录运行：

```bash
python3 -m unittest discover -s link/examples/agent-lamp -v
bin/figos check agentlamp
# 仅 macOS：独立模拟器和临时身份，使用本机 7790 配对端口及局域网发现
python3 link/examples/agent-lamp/test_link.py
```

`test_link.py` 通过真实 Link 套接字检查 CLI 上报、模拟器截图中五种状态的锅柄颜色和锅内画面、等待时点屏不可授权和点屏确认，使用模拟器代替真机。自动化配对参数 `--yes` 只对本机模拟器地址生效。

同型号参考：[DanWahlin/agent-buddy](https://github.com/DanWahlin/agent-buddy)。借鉴了事件归一化、子任务租约和忽略 `idle_prompt` 误报的思路。灯色、点屏确认和 Link 通信按 figOS-CN 实现。接口参考：[Claude Code Hooks](https://code.claude.com/docs/en/hooks)、[Codex Hook 定义](https://github.com/openai/codex/blob/main/codex-rs/protocol/src/hooks.rs)。
