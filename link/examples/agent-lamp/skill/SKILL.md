---
name: figos-agent-lamp
description: Connect any coding agent (pi, Claude Code, Codex, WorkBuddy, Cursor, or custom scripts) to the figOS-CN smart pocket watch status light ("任务灯"). Use when the user asks to set up, connect, pair, troubleshoot, or report live task progress (working/waiting/done/error) to their ESP32 desk status lamp.
---

# figOS-CN 任务灯接入指南（Agent Lamp Skill）

有本机命令执行权限的 Agent 可用此 Skill 向 figOS-CN 怀表的「任务灯」上报工作状态。已开启原生 Hook 的会话不重复上报。

## 灯光与状态语义

| 状态值 | 怀表灯效 | 含义 |
| --- | --- | --- |
| `working` | 煎蛋滑动，红色锅柄和沙漏 | 正在思考、编代码或执行命令 |
| `waiting` | 锅铲托起煎蛋，浮动问号、黄色锅柄和提示音 | 等待用户审批、回答问题或人工介入（优先级最高） |
| `done` | 葱花煎蛋，绿色锅柄、对勾和成功音 | 保持连接、前台且无更高优先级任务时，点屏确认当前结果 |
| `error` | 煎焦冒烟，橙红锅柄快闪、叉号和失败音 | 关键步骤失败或中断 |
| `idle` | 空锅 | 空闲（可自然息屏省电） |

多窗口优先级：`waiting > error > working > done > idle`。多个终端同时运行时，单个会话结束不会覆盖另一个仍在工作的会话。

## 核心脚本位置

`<SCRIPT_DIR>` 指仓库内 `link/examples/agent-lamp/skill` 的绝对路径。若只复制了本文件，请先定位仓库内的 `agent_lamp.py`，后续命令使用其真实路径。

- 守护进程与 CLI：`../agent_lamp.py`（纯 Python 3.10+ 标准库，复用 `figOS/link/py`，无第三方依赖）
- 默认本机 HTTP 接口：`http://127.0.0.1:18765`（可通过环境变量 `FIGOS_AGENT_LAMP_PORT` 修改）

## 场景 A：用户要求「接入/安装怀表任务灯」

按顺序执行并先向用户确认会修改哪些配置文件：

1. **检查守护进程是否已运行**：
   ```bash
   python3 "<SCRIPT_DIR>/../agent_lamp.py" status
   ```
   若未运行，指导用户在单独终端启动：
   ```bash
   # 首次使用先配对（怀表进入：设置 › 已连接的设备 › 配对）
   python3 "<SCRIPT_DIR>/../agent_lamp.py" pair
   # 配对后在怀表“任务灯”中授予该电脑权限，然后常驻运行：
   python3 "<SCRIPT_DIR>/../agent_lamp.py" serve
   ```
   Linux 环境在 `pair` 和 `serve` 子命令之前加 `--key-store file`。

2. **预览并安装原生 Hook / 扩展**（Claude Code、Codex、Cursor、pi，需客户端支持相应事件）：
   ```bash
   python3 "<SCRIPT_DIR>/../agent_lamp.py" install-hooks --agent auto --dry-run
   ```
   向用户说明将写入的配置路径（已有文件会自动备份 `*.agent-lamp.bak`），获批后执行：
   ```bash
   python3 "<SCRIPT_DIR>/../agent_lamp.py" install-hooks --agent auto
   ```
   安装完成后提醒用户重新加载并按客户端要求确认信任。若要回滚，获批后对本次安装的适配器逐个执行 `uninstall-hooks --agent 名称`。

3. **验证链路**：
   ```bash
   python3 "<SCRIPT_DIR>/../agent_lamp.py" report working --agent "Test"
   python3 "<SCRIPT_DIR>/../agent_lamp.py" report done --agent "Test"
   ```

## 场景 B：没有原生 Hook 的 Agent（如 WorkBuddy 或通用对话 Agent）主动播报

在用户希望同步进度时，给每个会话分配稳定且非空的 `SESSION_ID`。调用失败不影响主任务。黄色锅柄只提醒用户，到电脑上回答后重新上报 `working`；长任务每隔几分钟续报一次。用户取消时上报 `idle`。

- **开始长任务时**：
  ```bash
  python3 "<SCRIPT_DIR>/../agent_lamp.py" report working --agent "WorkBuddy" --session "$SESSION_ID"
  ```
- **需要用户做决定或人工确认时**：
  ```bash
  python3 "<SCRIPT_DIR>/../agent_lamp.py" report waiting --agent "WorkBuddy" --session "$SESSION_ID"
  ```
- **任务完成时**：
  ```bash
  python3 "<SCRIPT_DIR>/../agent_lamp.py" report done --agent "WorkBuddy" --session "$SESSION_ID"
  ```
- **任务失败中止时**：
  ```bash
  python3 "<SCRIPT_DIR>/../agent_lamp.py" report error --agent "WorkBuddy" --session "$SESSION_ID"
  ```

或者直接 POST JSON 到 `http://127.0.0.1:18765/event`：

```json
{
  "event": "working",
  "agent": "WorkBuddy",
  "session_id": "main",
  "title": "Build"
}
```

## 注意事项

- 不要在标题或事件载荷中发送 API Key、密码、Cookie 或私密代码正文。
- 仅在 `127.0.0.1` 监听本地上报，怀表通信走 figOS Link 局域网 Noise 加密通道。
