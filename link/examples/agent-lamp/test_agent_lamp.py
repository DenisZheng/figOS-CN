"""agent-lamp 状态聚合器与适配器单元测试（纯标准库 unittest）。"""

from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

from adapters import (
    install_claude_hooks,
    install_codex_hooks,
    install_cursor_hooks,
    install_pi_extension,
    normalize_hook_payload,
    uninstall_claude_hooks,
    uninstall_codex_hooks,
    uninstall_cursor_hooks,
    uninstall_pi_extension,
)
from coordinator import AgentCoordinator


class FakeClock:
    def __init__(self, t: float = 1000.0) -> None:
        self.t = t

    def __call__(self) -> float:
        return self.t

    def advance(self, dt: float) -> None:
        self.t += dt


class CoordinatorTest(unittest.TestCase):
    def test_single_session_lifecycle_and_persistent_done(self) -> None:
        clk = FakeClock()
        c = AgentCoordinator(now=clk)

        snap, changed = c.handle_event("prompt", agent="Claude", session_id="s1", title="重构模块")
        self.assertTrue(changed)
        self.assertEqual(snap["state"], "working")
        self.assertEqual(snap["agent"], "Claude")
        self.assertEqual(snap["active"], 1)

        snap, changed = c.handle_event("done", agent="Claude", session_id="s1")
        self.assertTrue(changed)
        self.assertEqual(snap["state"], "done")

        # 绿灯常亮，即使过了很久也不会自动变回 idle，直到点屏确认
        clk.advance(900)
        snap, changed = c.sweep()
        self.assertFalse(changed)
        self.assertEqual(snap["state"], "done")

        # 点屏确认后回到 idle
        self.assertTrue(c.acknowledge())
        self.assertEqual(c.snapshot()["state"], "idle")

    def test_multi_agent_priority_and_waiting_on(self) -> None:
        clk = FakeClock()
        c = AgentCoordinator(now=clk)

        c.handle_event("prompt", agent="Codex", session_id="c1")
        c.handle_event("prompt", agent="pi", session_id="p1")
        # pi 触发交互式提问 -> waiting 优先级高于 Codex 的 working
        snap, _ = c.handle_event("tool_start", agent="pi", session_id="p1", tool_name="ask_user_question")
        self.assertEqual(snap["state"], "waiting")
        self.assertEqual(snap["agent"], "pi")
        self.assertEqual(snap["active"], 2)

        # 不相关工具结束不会误清 waiting
        snap, _ = c.handle_event("tool_end", agent="pi", session_id="p1", tool_name="bash")
        self.assertEqual(snap["state"], "waiting")

        # 对应工具结束后回到 working
        snap, _ = c.handle_event("tool_end", agent="pi", session_id="p1", tool_name="ask_user_question")
        self.assertEqual(snap["state"], "working")

        # pi 完成了，但 Codex 还在跑 -> 依然保持 working（不被完成盖掉）
        snap, _ = c.handle_event("done", agent="pi", session_id="p1")
        self.assertEqual(snap["state"], "working")
        self.assertEqual(snap["agent"], "Codex")

        # Codex 也完成后进入绿灯
        snap, _ = c.handle_event("done", agent="Codex", session_id="c1")
        self.assertEqual(snap["state"], "done")

    def test_idle_prompt_ignored_and_lease_expiry(self) -> None:
        clk = FakeClock()
        c = AgentCoordinator(active_lease_s=60, now=clk)

        c.handle_event("prompt", agent="Claude", session_id="s1")
        c.handle_event("done", agent="Claude", session_id="s1")
        self.assertEqual(c.snapshot()["state"], "done")

        # 60s 后的 idle_prompt 不应触发黄灯
        snap, changed = c.handle_event(
            "notification", agent="Claude", session_id="s1", notification_type="idle_prompt"
        )
        self.assertFalse(changed)
        self.assertEqual(snap["state"], "done")

        # 子代理运行中且主任务未结束；超时后 sweep 清理回 idle
        c.acknowledge()
        c.handle_event("prompt", agent="WorkBuddy", session_id="w1")
        self.assertEqual(c.snapshot()["state"], "working")
        clk.advance(65)
        snap, changed = c.sweep()
        self.assertTrue(changed)
        self.assertEqual(snap["state"], "idle")

    def test_ack_only_visible_result(self):
        c = AgentCoordinator(now=FakeClock())
        c.handle_event("done", agent="pi", session_id="a", force_done=True)
        first, _ = c.handle_event("done", agent="pi", session_id="b", force_done=True)
        self.assertEqual(first["active"], 2)
        self.assertTrue(c.acknowledge(first["seq"]))
        self.assertFalse(c.acknowledge(first["seq"]))
        self.assertEqual(c.snapshot()["active"], 1)
        c.handle_event("waiting", agent="Codex")
        self.assertFalse(c.acknowledge())
        self.assertEqual(c.snapshot()["state"], "waiting")
        c.handle_event("working", agent="Codex")
        c.handle_event("error", agent="Codex")
        c.handle_event("done", agent="Codex")
        self.assertEqual(c.snapshot()["state"], "error")
        self.assertTrue(c.acknowledge())
        self.assertEqual(c.snapshot()["state"], "done")

    def test_subagent_and_session_exit(self):
        clk = FakeClock()
        c = AgentCoordinator(now=clk, subagent_lease_s=20)
        c.handle_event("prompt")
        c.handle_event("subagent_start", subagent_id="worker")
        c.handle_event("done")
        clk.advance(5)
        self.assertEqual(c.snapshot()["elapsed"], 5)
        self.assertEqual(c.snapshot()["state"], "working")
        clk.advance(16)
        self.assertEqual(c.sweep()[0]["state"], "done")
        c.handle_event("session_end")
        c.handle_event("session_start")
        c.handle_event("tool_end")
        self.assertEqual(c.snapshot()["state"], "done")

    def test_keep_unrelated_extensions_and_hooks(self):
        with tempfile.TemporaryDirectory() as td:
            home = Path(td)
            cli = home / "test space" / "agent_lamp.py"
            cfg, _ = install_codex_hooks(cli, home=home, dry_run=True)
            self.assertFalse(cfg.exists())
            install_codex_hooks(cli, home=home)
            install_codex_hooks(cli, home=home)
            data = json.loads(cfg.read_text())
            self.assertEqual(len(data["hooks"]["PermissionRequest"]), 1)
            other = {"type": "command", "command": "echo agent-lamp"}
            data["hooks"]["Stop"][0]["hooks"].append(other)
            cfg.write_text(json.dumps(data))
            uninstall_codex_hooks(home=home)
            self.assertEqual(json.loads(cfg.read_text())["hooks"]["Stop"], [{"hooks": [other]}])
            ext, _ = install_pi_extension(cli, home=home, dry_run=True)
            ext.parent.mkdir(parents=True)
            ext.write_text("// custom")
            with self.assertRaises(FileExistsError):
                install_pi_extension(cli, home=home)
            uninstall_pi_extension(home=home)
            self.assertEqual(ext.read_text(), "// custom")

    def test_normalize_and_install_uninstall_hooks(self) -> None:
        norm = normalize_hook_payload("codex", "", {"type": "agent-turn-complete", "thread-id": "t9"})
        self.assertIsNotNone(norm)
        assert norm is not None
        self.assertEqual(norm["agent"], "Codex")
        self.assertEqual(norm["event"], "done")
        self.assertTrue(norm["force_done"])

        self.assertIsNone(normalize_hook_payload("claude", "Stop", {"headless": True}))

        with tempfile.TemporaryDirectory() as td:
            home = Path(td)
            cli = home / "agent_lamp.py"
            # 预先写入无关用户配置，确保安装和卸载都不会破坏它
            claude_cfg = home / ".claude" / "settings.json"
            claude_cfg.parent.mkdir(parents=True)
            claude_cfg.write_text(json.dumps({"theme": "dark", "hooks": {"Stop": [{"hooks": [{"type": "command", "command": "echo keep"}]}]}}))

            install_claude_hooks(cli, home=home)
            data = json.loads(claude_cfg.read_text())
            self.assertEqual(data["theme"], "dark")
            self.assertEqual(len(data["hooks"]["Stop"]), 2)

            uninstall_claude_hooks(home=home)
            data = json.loads(claude_cfg.read_text())
            self.assertEqual(len(data["hooks"]["Stop"]), 1)

            install_codex_hooks(cli, home=home)
            self.assertTrue((home / ".codex" / "hooks.json").exists())
            uninstall_codex_hooks(home=home)

            install_cursor_hooks(cli, home=home)
            self.assertTrue((home / ".cursor" / "hooks.json").exists())
            uninstall_cursor_hooks(home=home)

            ext_path, _ = install_pi_extension(cli, home=home)
            self.assertTrue(ext_path.exists())
            uninstall_pi_extension(home=home)
            self.assertFalse(ext_path.exists())


if __name__ == "__main__":
    unittest.main()
