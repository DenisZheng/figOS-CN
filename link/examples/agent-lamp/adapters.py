"""主流 Coding Agent 钩子归一化与安全安装/卸载器。

支持原生自动接入：
- Claude Code (~/.claude/settings.json)
- Codex (~/.codex/hooks.json)
- Cursor (~/.cursor/hooks.json)
- pi (~/.pi/agent/extensions/agent-lamp.ts)
- WorkBuddy / 任意其他支持 Skill 或 CLI 的 Agent（通过 SKILL.md + CLI 上报）
"""

from __future__ import annotations

import json
import os
import shutil
import shlex
import subprocess
import sys
from pathlib import Path
from typing import Any

PI_MARKER = "// figOS Agent Lamp 自动生成的 pi 扩展。"

# 各家原始钩子事件名到标准事件的映射
CLAUDE_EVENT_MAP = {
    "SessionStart": "session_start",
    "UserPromptSubmit": "prompt",
    "PreToolUse": "tool_start",
    "PostToolUse": "tool_end",
    "PostToolUseFailure": "tool_error",
    "PermissionRequest": "attention",
    "Notification": "notification",
    "SubagentStart": "subagent_start",
    "SubagentStop": "subagent_end",
    "Stop": "done",
    "SessionEnd": "session_end",
    "StopFailure": "error",
    "Interrupt": "idle",
}

CODEX_EVENT_MAP = {
    "SessionStart": "session_start",
    "UserPromptSubmit": "prompt",
    "PreToolUse": "tool_start",
    "PostToolUse": "tool_end",
    "Stop": "done",
    "PermissionRequest": "attention",
    "SessionEnd": "session_end",
    "Interrupt": "idle",
    "agent-turn-complete": "done",
    "approval-requested": "attention",
}

CURSOR_EVENT_MAP = {
    "beforeSubmitPrompt": "prompt",
    "preToolUse": "tool_start",
    "postToolUse": "tool_end",
    "stop": "done",
    "afterAgentResponse": "done",
}


def normalize_hook_payload(agent: str, native_event: str, payload: dict[str, Any]) -> dict[str, Any] | None:
    """把各家 Agent 的原始 hook payload 归一化为统一事件字典。"""
    ag = (agent or "Agent").strip()
    ag_l = ag.lower()
    ev = (native_event or "").strip()

    # 若 payload 里带了事件类型字段（例如 Codex notify JSON）
    if not ev:
        ev = str(payload.get("hook_event_name") or payload.get("type") or payload.get("event") or "").strip()

    # 忽略明显的一次性无头运行（无法交互）
    if payload.get("headless") is True or payload.get("non_interactive") is True:
        return None

    if ag_l in ("claude", "claudecode", "claude-code"):
        std_event = CLAUDE_EVENT_MAP.get(ev, ev.lower())
        display_agent = "Claude"
    elif ag_l == "codex":
        std_event = CODEX_EVENT_MAP.get(ev, ev.lower())
        display_agent = "Codex"
    elif ag_l == "cursor":
        std_event = CURSOR_EVENT_MAP.get(ev, ev.lower())
        display_agent = "Cursor"
    elif ag_l == "pi":
        display_agent = "pi"
        std_event = ev.lower()
    elif ag_l == "workbuddy":
        display_agent = "WorkBuddy"
        std_event = ev.lower()
    else:
        display_agent = ag[:24] or "Agent"
        std_event = ev.lower()

    session_id = str(
        payload.get("session_id")
        or payload.get("sessionId")
        or payload.get("conversation_id")
        or payload.get("thread-id")
        or payload.get("thread_id")
        or "default"
    )
    tool_name = str(payload.get("tool_name") or payload.get("toolName") or payload.get("tool") or "")
    subagent_id = str(payload.get("subagent_id") or payload.get("subagentId") or payload.get("agent_id") or "")
    notification_type = str(payload.get("notification_type") or payload.get("notificationType") or "")
    title = str(payload.get("title") or "") if ag_l not in ("claude", "codex", "cursor") else ""

    return {
        "event": std_event,
        "agent": display_agent,
        "session_id": session_id,
        "tool_name": tool_name,
        "subagent_id": subagent_id,
        "notification_type": notification_type,
        "title": title[:48],
        # Codex 的 agent-turn-complete 只发结束通知，没有前置 working，需强制进入绿灯
        "force_done": (ev == "agent-turn-complete") or bool(payload.get("force_done")),
    }


def _backup_file(path: Path) -> None:
    if path.exists():
        bak = path.with_name(path.name + ".agent-lamp.bak")
        if not bak.exists():
            shutil.copy2(path, bak)


def _read_json(path: Path) -> dict[str, Any]:
    if not path.exists():
        return {}
    raw = path.read_text(encoding="utf-8").strip()
    return json.loads(raw) if raw else {}


def _write_json(path: Path, data: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def _ours(item: Any, agent: str, event: str) -> bool:
    command = item.get("command") if isinstance(item, dict) else None
    if not isinstance(command, str):
        return False
    try:
        argv = shlex.split(command, posix=os.name != "nt")
    except ValueError:
        return False
    return (len(argv) == 5 and Path(argv[1].strip('"')).name == "agent_lamp.py"
            and argv[2:] == ["hook", agent, event])


def _strip_ours(entries: list, agent: str, event: str) -> list:
    if not isinstance(entries, list):
        raise ValueError(f"保留原配置：hooks.{event} 应为数组")
    out = []
    for item in entries:
        if _ours(item, agent, event):
            continue
        group = item.get("hooks") if isinstance(item, dict) else None
        if isinstance(group, list) and any(_ours(h, agent, event) for h in group):
            keep = [h for h in group if not _ours(h, agent, event)]
            if keep:
                out.append({**item, "hooks": keep})
        else:
            out.append(item)
    return out


EVENTS = {
    "claude": tuple(CLAUDE_EVENT_MAP),
    "codex": tuple(k for k in CODEX_EVENT_MAP if "-" not in k),
    "cursor": ("beforeSubmitPrompt", "preToolUse", "postToolUse", "stop"),
}


def _configure(agent: str, script: Path | None, home: Path | None, dry_run: bool = False) -> tuple[Path, str]:
    filename = "settings.json" if agent == "claude" else "hooks.json"
    path = (home or Path.home()) / f".{agent}" / filename
    if not script and not path.exists():
        return path, "not_found"
    data = _read_json(path)
    original = json.dumps(data)
    if not script and "hooks" not in data:
        return path, "not_managed"
    if agent == "cursor" and script:
        data.setdefault("version", 1)
    hooks = data.setdefault("hooks", {})
    if not isinstance(hooks, dict):
        raise ValueError(f"保留原配置：{path} 的 hooks 不是对象")
    for event in EVENTS[agent]:
        existing = hooks.get(event, [])
        cleaned = _strip_ours(existing, agent, event)
        if script:
            argv = [sys.executable, str(script), "hook", agent, event]
            command = subprocess.list2cmdline(argv) if os.name == "nt" else shlex.join(argv)
            if agent == "cursor":
                cleaned.append({"command": command})
            else:
                hook = {"type": "command", "command": command, "timeout": 3}
                if event != "SessionEnd":
                    hook["async"] = True
                cleaned.append({"hooks": [hook]})
        if cleaned == existing:
            continue
        if cleaned:
            hooks[event] = cleaned
        else:
            del hooks[event]
    if json.dumps(data) == original:
        return path, "unchanged"
    if not dry_run:
        _backup_file(path)
        _write_json(path, data)
    return path, "installed" if script else "removed"


def install_claude_hooks(cli_script: Path, *, home: Path | None = None, dry_run: bool = False) -> tuple[Path, str]:
    return _configure("claude", cli_script, home, dry_run)


def uninstall_claude_hooks(*, home: Path | None = None) -> tuple[Path, str]:
    return _configure("claude", None, home)


def install_codex_hooks(cli_script: Path, *, home: Path | None = None, dry_run: bool = False) -> tuple[Path, str]:
    return _configure("codex", cli_script, home, dry_run)


def uninstall_codex_hooks(*, home: Path | None = None) -> tuple[Path, str]:
    return _configure("codex", None, home)


def install_cursor_hooks(cli_script: Path, *, home: Path | None = None, dry_run: bool = False) -> tuple[Path, str]:
    return _configure("cursor", cli_script, home, dry_run)


def uninstall_cursor_hooks(*, home: Path | None = None) -> tuple[Path, str]:
    return _configure("cursor", None, home)


def _pi_path(home):
    return (home or Path.home()) / ".pi" / "agent" / "extensions" / "agent-lamp.ts"


def install_pi_extension(cli_script: Path, *, home: Path | None = None, dry_run: bool = False) -> tuple[Path, str]:
    path = _pi_path(home)
    src = Path(__file__).with_name("agent-lamp.ts").read_text(encoding="utf-8")
    if path.exists():
        old = path.read_text(encoding="utf-8")
        if old == src:
            return path, "unchanged"
        if not old.startswith(PI_MARKER):
            raise FileExistsError(f"保留已有扩展：{path}")
    if not dry_run:
        path.parent.mkdir(parents=True, exist_ok=True)
        _backup_file(path)
        path.write_text(src, encoding="utf-8")
    return path, "installed"


def uninstall_pi_extension(*, home: Path | None = None) -> tuple[Path, str]:
    path = _pi_path(home)
    if not path.exists():
        return path, "not_found"
    if path.read_bytes() != Path(__file__).with_name("agent-lamp.ts").read_bytes():
        return path, "not_managed"
    path.unlink()
    return path, "removed"


def detect_installed_agents(*, home: Path | None = None) -> list[str]:
    """检测本机已存在的 Agent 配置目录。"""
    home_dir = home or Path.home()
    found = []
    if (home_dir / ".claude").exists():
        found.append("claude")
    if (home_dir / ".codex").exists():
        found.append("codex")
    if (home_dir / ".cursor").exists():
        found.append("cursor")
    if (home_dir / ".pi" / "agent").exists():
        found.append("pi")
    return found
