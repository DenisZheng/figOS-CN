#!/usr/bin/env python3
"""figOS 任务灯（Agent Lamp）电脑端守护进程与 CLI。

纯 Python 标准库 + figOS/link/py，零第三方依赖。
用法：
  python3 agent_lamp.py [--http-port 18765] [--key-store file|default] setup [HOST:PORT]
  python3 agent_lamp.py [--http-port 18765] [--key-store file|default] serve
  python3 agent_lamp.py pair [HOST:PORT]
  python3 agent_lamp.py report <working|waiting|done|error|idle|ack> [--agent NAME] [--session ID] [--title TEXT]
  python3 agent_lamp.py hook <claude|codex|cursor|pi|workbuddy|custom> [EVENT]
  python3 agent_lamp.py status
  python3 agent_lamp.py install-hooks [--agent auto|all|claude|codex|cursor|pi] [--dry-run]
  python3 agent_lamp.py uninstall-hooks [--agent all|claude|codex|cursor|pi]
"""

from __future__ import annotations

import argparse
import getpass
import asyncio
import json
import os
import sys
import urllib.error
import urllib.request
from pathlib import Path
from typing import Any

HERE = Path(__file__).resolve().parent
LINK_PY = HERE.parents[1] / "py"
if str(LINK_PY) not in sys.path:
    sys.path.insert(0, str(LINK_PY))
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

from adapters import (  # noqa: E402
    detect_installed_agents,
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
from coordinator import AgentCoordinator  # noqa: E402
from figlink import Errors, Host, LinkError, file_store  # noqa: E402

APP_ID = "dev.figos.agentlamp"
HOST_NAME = "Agent Lamp"
DEVICE_APP = "agentlamp"
DEFAULT_HTTP_HOST = "127.0.0.1"
DEFAULT_HTTP_PORT = int(os.environ.get("FIGOS_AGENT_LAMP_PORT", "18765"))


def _http_post_json(url: str, payload: dict[str, Any], timeout: float = 1.5) -> dict[str, Any] | None:
    data = json.dumps(payload, ensure_ascii=False).encode("utf-8")
    req = urllib.request.Request(
        url,
        data=data,
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            raw = resp.read().decode("utf-8", errors="replace").strip()
            return json.loads(raw) if raw else {}
    except (urllib.error.URLError, TimeoutError, OSError, json.JSONDecodeError):
        return None


def _http_get_json(url: str, timeout: float = 1.5) -> dict[str, Any] | None:
    try:
        with urllib.request.urlopen(url, timeout=timeout) as resp:
            raw = resp.read().decode("utf-8", errors="replace").strip()
            return json.loads(raw) if raw else {}
    except (urllib.error.URLError, TimeoutError, OSError, json.JSONDecodeError):
        return None


def _open_keystore(mode: str, data_dir: str | None):
    if mode == "file":
        base = Path(data_dir) if data_dir else (Path.home() / ".figos-agent-lamp")
        base.mkdir(parents=True, exist_ok=True)
        return file_store(str(base / "host.key"))
    return None


class AgentLampServer:
    """把本地 HTTP 状态上报桥接到 figOS Link 怀表端。"""

    def __init__(self, host: Host, coordinator: AgentCoordinator, http_port: int) -> None:
        self.host = host
        self.coord = coordinator
        self.http_port = http_port
        self._http_server: asyncio.AbstractServer | None = None
        self._sweep_task: asyncio.Task[None] | None = None

    def _broadcast_state(self, snapshot: dict[str, Any]) -> None:
        for dev in self.host.devices():
            if dev.connected and DEVICE_APP in dev.granted:
                try:
                    self.host.send(dev.id, DEVICE_APP, "state", snapshot)
                except Exception as exc:
                    print(f"[agent-lamp] send to {dev.name} failed: {exc}", flush=True)

    def _on_connect(self, dev) -> None:
        print(f"[agent-lamp] connected: {dev.name}", flush=True)
        try:
            self.host.send(dev.id, DEVICE_APP, "state", self.coord.snapshot())
        except Exception as exc:
            print(f"[agent-lamp] initial push failed: {exc}", flush=True)

    def _on_request(self, req):
        if req.path == "state":
            return self.coord.snapshot()
        if req.path == "ack":
            data = req.json()
            if not isinstance(data, dict) or type(data.get("seq")) is not int:
                raise LinkError(Errors.BAD_FRAME, "ack requires seq")
            changed = self.coord.acknowledge(data["seq"])
            snap = self.coord.snapshot()
            if changed:
                self._broadcast_state(snap)
            return snap
        raise LinkError(Errors.UNKNOWN_PATH, f"unknown path: {req.path}")

    async def _handle_http_client(
        self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter
    ) -> None:
        try:
            head = await asyncio.wait_for(reader.readuntil(b"\r\n\r\n"), timeout=3.0)
            lines = head.decode("iso-8859-1", errors="replace").split("\r\n")
            if not lines or len(lines[0].split(" ")) < 2:
                raise ValueError("无效请求行")
            method, path = lines[0].split(" ")[:2]
            headers: dict[str, str] = {}
            for line in lines[1:]:
                if ":" in line:
                    k, v = line.split(":", 1)
                    headers[k.strip().lower()] = v.strip()
            content_len = int(headers.get("content-length", "0") or "0")
            body = b""
            if not 0 <= content_len <= 65536:
                raise ValueError("无效长度")
            if method == "POST" and headers.get("content-type", "").split(";")[0].strip().lower() != "application/json":
                raise ValueError("需要 JSON")
            if content_len > 0:
                body = await asyncio.wait_for(reader.readexactly(content_len), timeout=3.0)

            status = "200 OK"
            resp_obj: dict[str, Any]
            if method == "GET" and path in ("/health", "/status"):
                resp_obj = {
                    "ok": True,
                    "state": self.coord.snapshot(),
                    "devices": [
                        {"id": d.id, "name": d.name, "connected": d.connected}
                        for d in self.host.devices()
                    ],
                }
            elif method == "POST" and path == "/event":
                data = json.loads(body.decode("utf-8") or "{}")
                if not isinstance(data, dict):
                    raise ValueError("需要 JSON 对象")
                snap, changed = self.coord.handle_event(
                    str(data.get("event", "")),
                    agent=str(data.get("agent", "Agent")),
                    session_id=str(data.get("session_id", "default")),
                    title=str(data.get("title", "")),
                    tool_name=str(data.get("tool_name", "")),
                    subagent_id=str(data.get("subagent_id", "")),
                    notification_type=str(data.get("notification_type", "")),
                    force_done=bool(data.get("force_done", False)),
                )
                if changed:
                    self._broadcast_state(snap)
                resp_obj = {"ok": True, "changed": changed, "state": snap}
            elif method == "POST" and path == "/ack":
                changed = self.coord.acknowledge()
                snap = self.coord.snapshot()
                if changed:
                    self._broadcast_state(snap)
                resp_obj = {"ok": True, "changed": changed, "state": snap}
            else:
                status = "404 Not Found"
                resp_obj = {"ok": False, "error": "not_found"}

        except (ValueError, asyncio.IncompleteReadError, asyncio.LimitOverrunError, asyncio.TimeoutError):
            status, resp_obj = "400 Bad Request", {"ok": False, "error": "bad_request"}
        try:
            raw = json.dumps(resp_obj, ensure_ascii=False).encode("utf-8")
            writer.write(
                f"HTTP/1.1 {status}\r\n"
                f"Content-Type: application/json; charset=utf-8\r\n"
                f"Content-Length: {len(raw)}\r\n"
                f"Connection: close\r\n\r\n".encode("ascii")
                + raw
            )
            await writer.drain()
        finally:
            writer.close()
            await writer.wait_closed()

    async def _sweep_loop(self) -> None:
        while True:
            await asyncio.sleep(5.0)
            snap, changed = self.coord.sweep()
            if changed:
                self._broadcast_state(snap)

    async def start(self) -> None:
        self.host.serve(
            DEVICE_APP,
            caps=["agentlamp.state", "agentlamp.ack"],
            version=1,
            on_request=self._on_request,
            on_connect=self._on_connect,
        )
        await self.host.start()
        self._http_server = await asyncio.start_server(
            self._handle_http_client, DEFAULT_HTTP_HOST, self.http_port
        )
        self._sweep_task = asyncio.create_task(self._sweep_loop())
        devs = ", ".join(d.name for d in self.host.devices()) or "尚未配对设备"
        print(
            f"[agent-lamp] Link port={self.host.port}, HTTP=http://{DEFAULT_HTTP_HOST}:{self.http_port}, devices={devs}",
            flush=True,
        )

    async def close(self) -> None:
        if self._sweep_task:
            self._sweep_task.cancel()
        if self._http_server:
            self._http_server.close()
            await self._http_server.wait_closed()
        await self.host.close()


async def _run_serve(args: argparse.Namespace) -> int:
    ks = _open_keystore(args.key_store, args.data_dir)
    host = await Host.open(
        app_id=APP_ID,
        name=HOST_NAME,
        key_store=ks,
        data_dir=args.data_dir,
    )
    server = AgentLampServer(host, AgentCoordinator(), args.http_port)
    await server.start()
    try:
        while True:
            await asyncio.sleep(3600)
    except (KeyboardInterrupt, asyncio.CancelledError):
        pass
    finally:
        await server.close()
    return 0


async def _pair_interactive(host: Host, address: str | None = None, auto_yes: bool = False):
    async def on_code(code, device):
        if auto_yes and address == "127.0.0.1:7790":
            return True
        ans = await asyncio.to_thread(
            getpass.getpass,
            f"请按怀表显示输入设备 {device.name} 的配对码（不含空格）：",
        )
        return ans.replace(" ", "").strip() == code.replace(" ", "")

    return await host.pair(on_code=on_code, address=address)


async def _run_pair(args: argparse.Namespace) -> int:
    ks = _open_keystore(args.key_store, args.data_dir)
    host = await Host.open(
        app_id=APP_ID,
        name=HOST_NAME,
        key_store=ks,
        data_dir=args.data_dir,
    )
    host.serve(DEVICE_APP, caps=["agentlamp.state", "agentlamp.ack"], version=1)
    await host.start()
    try:
        dev = await _pair_interactive(host, address=args.address, auto_yes=args.yes)
        print(f"配对成功：{dev.name}（已授权应用：{', '.join(dev.granted) or '待手表端开启'}）")
    finally:
        await host.close()
    return 0


async def _run_setup(args: argparse.Namespace) -> int:
    """一键引导：检查配对 -> 按需安装本机 Agent Hook -> 前台启动服务（不注册开机自启）。"""
    ks = _open_keystore(args.key_store, args.data_dir)
    host = await Host.open(
        app_id=APP_ID,
        name=HOST_NAME,
        key_store=ks,
        data_dir=args.data_dir,
    )
    server = AgentLampServer(host, AgentCoordinator(), args.http_port)
    await server.start()
    try:
        devs = host.devices()
        if not devs:
            print("尚未配对怀表。请先在怀表打开「设置 › 已连接的设备 › 配对」（或打开任务灯点「配对」）。")
            addr = args.address
            if addr is None and sys.stdin.isatty():
                raw = await asyncio.to_thread(
                    input, "直接回车自动发现局域网怀表，或输入怀表显示的地址（如 192.168.1.10:7790）："
                )
                addr = raw.strip() or None
            dev = await _pair_interactive(host, address=addr)
            print(f"配对成功：{dev.name}（已授权应用：{', '.join(dev.granted) or '待手表端开启'}）")
        else:
            print(f"已配对怀表：{', '.join(d.name for d in devs)}")

        if args.agent != "none":
            targets = detect_installed_agents() if args.agent == "auto" else (
                ["claude", "codex", "cursor", "pi"] if args.agent == "all" else [args.agent]
            )
            if targets:
                do_install = True
                if sys.stdin.isatty() and args.agent == "auto":
                    ans = await asyncio.to_thread(
                        input, f"检测到本机 Agent：{', '.join(targets)}，是否安装/更新 Hook？[Y/n] "
                    )
                    do_install = ans.strip().lower() not in ("n", "no")
                if do_install:
                    _run_install_hooks(argparse.Namespace(agent=args.agent, dry_run=False))
                    print("提示：请重启已打开的 Agent 会话以加载 Hook。")
            else:
                print("未检测到 Claude/Codex/Cursor/pi 配置目录，跳过 Hook 安装（可用 Skill 或 report 上报）。")

        if args.no_serve:
            return 0
        print("任务灯服务运行中（前台运行，不注册开机自启；按 Ctrl+C 停止）...")
        while True:
            await asyncio.sleep(3600)
    except (KeyboardInterrupt, asyncio.CancelledError):
        pass
    finally:
        await server.close()
    return 0


def _run_report(args: argparse.Namespace) -> int:
    url = f"http://{DEFAULT_HTTP_HOST}:{args.http_port}/event"
    payload = {
        "event": args.state,
        "agent": args.agent,
        "session_id": args.session,
        "title": args.title,
        "force_done": args.state == "done",
    }
    res = _http_post_json(url, payload)
    if res is None:
        if not args.quiet:
            print("[agent-lamp] 上报失败，请检查守护进程及端口", file=sys.stderr)
        return 1
    if not args.quiet:
        print(json.dumps(res, ensure_ascii=False))
    return 0


def _run_hook(args: argparse.Namespace) -> int:
    """所有 Agent hook 的统一入口：极快读取 stdin JSON，归一化并 POST 到本机守护进程，永远 exit 0。"""
    raw = ""
    if not sys.stdin.isatty():
        try:
            raw = sys.stdin.read()
        except OSError:
            return 0
    payload: dict[str, Any] = {}
    if raw.strip():
        try:
            parsed = json.loads(raw)
            if isinstance(parsed, dict):
                payload = parsed
        except json.JSONDecodeError:
            return 0
    if args.title:
        payload["title"] = args.title

    norm = normalize_hook_payload(args.agent, args.event or "", payload)
    if norm is not None:
        _http_post_json(f"http://{DEFAULT_HTTP_HOST}:{args.http_port}/event", norm, timeout=1.0)
    return 0


def _run_status(args: argparse.Namespace) -> int:
    res = _http_get_json(f"http://{DEFAULT_HTTP_HOST}:{args.http_port}/status")
    if res is None:
        print(json.dumps({"ok": False, "running": False}, ensure_ascii=False))
        return 1
    print(json.dumps(res, ensure_ascii=False, indent=2))
    return 0


def _run_install_hooks(args: argparse.Namespace) -> int:
    cli_script = Path(__file__).resolve()
    targets = detect_installed_agents() if args.agent == "auto" else (
        ["claude", "codex", "cursor", "pi"] if args.agent == "all" else [args.agent]
    )
    fn_map = {
        "claude": install_claude_hooks,
        "codex": install_codex_hooks,
        "cursor": install_cursor_hooks,
        "pi": install_pi_extension,
    }
    if not targets:
        print("未检测到已安装的 Claude/Codex/Cursor/pi 配置目录；可用 --agent all 强制安装，或用 Skill 主动上报。")
        return 0
    for name in targets:
        fn = fn_map.get(name)
        if not fn:
            continue
        path, status = fn(cli_script, dry_run=args.dry_run)
        prefix = "[dry-run] " if args.dry_run else ""
        print(f"{prefix}{name}: {status} -> {path}")
    return 0


def _run_uninstall_hooks(args: argparse.Namespace) -> int:
    targets = ["claude", "codex", "cursor", "pi"] if args.agent == "all" else [args.agent]
    fn_map = {
        "claude": uninstall_claude_hooks,
        "codex": uninstall_codex_hooks,
        "cursor": uninstall_cursor_hooks,
        "pi": uninstall_pi_extension,
    }
    for name in targets:
        fn = fn_map.get(name)
        if not fn:
            continue
        path, status = fn()
        print(f"{name}: {status} -> {path}")
    return 0


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="figOS 任务灯（Agent Lamp）主机守护进程与 CLI")
    p.add_argument("--http-port", type=int, default=DEFAULT_HTTP_PORT)
    p.add_argument("--key-store", choices=("default", "file"), default="default")
    p.add_argument("--data-dir", default=None)
    sub = p.add_subparsers(dest="cmd", required=True)

    p_setup = sub.add_parser("setup", help="一键引导：配对怀表、按需安装 Agent Hook 并前台运行服务")
    p_setup.add_argument("address", nargs="?", default=None, help="可选 HOST:PORT（留空用 mDNS 自动发现）")
    p_setup.add_argument(
        "--agent", choices=("auto", "all", "claude", "codex", "cursor", "pi", "none"), default="auto",
        help="要安装的 Agent 适配器（默认自动检测；none 跳过）",
    )
    p_setup.add_argument("--no-serve", action="store_true", help="完成引导后退出，不持续运行服务")

    sub.add_parser("serve", help="启动前台桥接服务（Link + 本地 HTTP）")

    p_pair = sub.add_parser("pair", help="与怀表配对（设置 › 已连接设备 › 配对）")
    p_pair.add_argument("address", nargs="?", default=None, help="可选 HOST:PORT（留空用 mDNS 自动发现）")
    p_pair.add_argument("--yes", action="store_true", help="自动确认配对码（仅用于本机模拟器自动化测试）")

    p_rep = sub.add_parser("report", help="主动上报一次状态（供 Skill 或任意脚本调用）")
    p_rep.add_argument("state", choices=("working", "waiting", "done", "error", "idle", "ack"))
    p_rep.add_argument("--agent", default="Agent")
    p_rep.add_argument("--session", default="default")
    p_rep.add_argument("--title", default="")
    p_rep.add_argument("--quiet", action="store_true")

    p_hook = sub.add_parser("hook", help="Agent 生命周期 Hook 统一入口（从 stdin 读 JSON）")
    p_hook.add_argument("agent")
    p_hook.add_argument("event", nargs="?", default="")
    p_hook.add_argument("--title", default="")

    sub.add_parser("status", help="查看当前聚合状态与已连接设备")

    p_ins = sub.add_parser("install-hooks", help="自动为本机 Agent 安装异步 Hook / 扩展")
    p_ins.add_argument("--agent", choices=("auto", "all", "claude", "codex", "cursor", "pi"), default="auto")
    p_ins.add_argument("--dry-run", action="store_true")

    p_un = sub.add_parser("uninstall-hooks", help="卸载本工具写入的 Hook / 扩展")
    p_un.add_argument("--agent", choices=("all", "claude", "codex", "cursor", "pi"), default="all")

    return p


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    if args.cmd == "setup":
        return asyncio.run(_run_setup(args))
    if args.cmd == "serve":
        return asyncio.run(_run_serve(args))
    if args.cmd == "pair":
        return asyncio.run(_run_pair(args))
    if args.cmd == "report":
        return _run_report(args)
    if args.cmd == "hook":
        return _run_hook(args)
    if args.cmd == "status":
        return _run_status(args)
    if args.cmd == "install-hooks":
        return _run_install_hooks(args)
    if args.cmd == "uninstall-hooks":
        return _run_uninstall_hooks(args)
    return 1


if __name__ == "__main__":
    sys.exit(main())
