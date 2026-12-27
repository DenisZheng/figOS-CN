"""多会话 Agent 状态聚合器。

借鉴 DanWahlin/agent-buddy 的状态协调与租约设计，把任意 Coding Agent 的
生命周期事件归一化为怀表任务灯的 5 种状态：
  waiting (黄) > error (橙红) > working (红) > done (绿，保持直到 ack 或新任务) > idle (空闲)
"""

from __future__ import annotations

import time
from dataclasses import dataclass, field
from typing import Callable

VALID_STATES = ("idle", "working", "waiting", "done", "error")
PRIORITY = {"waiting": 4, "error": 3, "working": 2, "done": 1, "idle": 0}


@dataclass
class SubagentLease:
    subagent_id: str
    lease_until: float
    last_event_at: float


@dataclass
class SessionRecord:
    key: str
    agent: str
    session_id: str
    title: str = ""
    started_at: float = 0.0
    last_seen_at: float = 0.0
    active_until: float = 0.0
    attention_until: float = 0.0
    attention_reason: str = ""  # "input" | "error" | ""
    waiting_on: set[str] = field(default_factory=set)
    had_work: bool = False
    done_pending: bool = False
    done_at: float = 0.0
    subagents: dict[str, SubagentLease] = field(default_factory=dict)


class AgentCoordinator:
    """维护多个 Agent/会话的实时状态并聚合成怀表端展示的单一状态快照。"""

    def __init__(
        self,
        *,
        active_lease_s: float = 600.0,
        attention_lease_s: float = 1800.0,
        subagent_lease_s: float = 1800.0,
        retained_session_s: float = 3600.0,
        now: Callable[[], float] = time.time,
    ) -> None:
        self._active_lease_s = active_lease_s
        self._attention_lease_s = attention_lease_s
        self._subagent_lease_s = subagent_lease_s
        self._retained_session_s = retained_session_s
        self._now = now
        self._sessions: dict[str, SessionRecord] = {}
        self._selected = None
        self._seq = 0
        self._last_snapshot: dict = self._compute_snapshot(now())

    def _get_or_create(self, agent: str, session_id: str, t: float) -> SessionRecord:
        agent_clean = (agent or "Agent").strip()[:24] or "Agent"
        sid = (session_id or "default").strip()[:48] or "default"
        key = f"{agent_clean}:{sid}"
        rec = self._sessions.get(key)
        if rec is None:
            rec = SessionRecord(
                key=key,
                agent=agent_clean,
                session_id=sid,
                started_at=t,
                last_seen_at=t,
            )
            self._sessions[key] = rec
        return rec

    def handle_event(
        self,
        event: str,
        *,
        agent: str = "Agent",
        session_id: str = "default",
        title: str = "",
        tool_name: str = "",
        subagent_id: str = "",
        notification_type: str = "",
        force_done: bool = False,
    ) -> tuple[dict, bool]:
        """处理单个标准事件，返回 (最新快照, 状态是否发生变化)。"""
        t = self._now()
        ev = (event or "").strip().lower()

        if ev == "ack":
            changed = self.acknowledge()
            return self.snapshot(), changed

        if ev not in {"session_start", "prompt", "working", "tool_start", "tool_end", "tool_error",
                      "error", "attention", "waiting", "notification", "subagent_start", "subagent_end",
                      "done", "idle", "session_end"}:
            raise ValueError("未知事件")

        # 过滤已知误报：Claude Code 结束 60 秒后的 idle_prompt 不应把绿灯变黄
        if ev == "notification" and notification_type.strip().lower() == "idle_prompt":
            return self._refresh(t)

        if ev == "session_start":
            return self._refresh(t)

        rec = self._get_or_create(agent, session_id, t)
        rec.last_seen_at = t
        if title:
            rec.title = title.strip()[:48]

        if ev in ("prompt", "working"):
            if rec.active_until <= t and not rec.subagents:
                rec.started_at = t
            rec.active_until = t + self._active_lease_s
            rec.done_pending = False
            rec.attention_until = 0.0
            rec.attention_reason = ""
            rec.waiting_on.clear()
            rec.had_work = True

        elif ev == "tool_start":
            if rec.attention_reason == "error":
                rec.attention_until = 0
                rec.attention_reason = ""
            if rec.active_until <= t and not rec.subagents:
                rec.started_at = t
            rec.active_until = t + self._active_lease_s
            rec.done_pending = False
            rec.had_work = True
            # AskUserQuestion 等交互类工具直接标为等待确认
            if tool_name.strip().lower() in ("askuserquestion", "ask_question", "ask_user_question"):
                rec.attention_until = t + self._attention_lease_s
                rec.attention_reason = "input"
                rec.waiting_on.add(tool_name.strip().lower())

        elif ev == "tool_end":
            if rec.done_pending:
                return self._refresh(t)
            rec.active_until = t + self._active_lease_s
            rec.had_work = True
            tn = tool_name.strip().lower()
            if rec.attention_reason == "input":
                # 若指定了等待工具名，则只有对应工具完成时才清除等待
                if not rec.waiting_on or not tn or tn in rec.waiting_on:
                    rec.attention_until = 0.0
                    rec.attention_reason = ""
                    rec.waiting_on.clear()

        elif ev in ("tool_error", "error"):
            rec.attention_until = t + self._attention_lease_s
            rec.attention_reason = "error"
            rec.had_work = False
            rec.waiting_on.clear()
            rec.active_until = 0.0
            rec.done_pending = False

        elif ev in ("attention", "waiting", "notification"):
            rec.attention_until = t + self._attention_lease_s
            rec.attention_reason = "input"
            if tool_name.strip():
                rec.waiting_on.add(tool_name.strip().lower())
            rec.done_pending = False

        elif ev == "subagent_start":
            sid = (subagent_id or "sub").strip()[:32]
            rec.subagents[sid] = SubagentLease(sid, t + self._subagent_lease_s, t)
            rec.active_until = max(rec.active_until, t + self._active_lease_s)
            rec.done_pending = False
            rec.had_work = True

        elif ev == "subagent_end":
            sid = (subagent_id or "sub").strip()[:32]
            rec.subagents.pop(sid, None)

        elif ev == "done":
            rec.active_until = 0.0
            # 子代理仍在运行时，等它结束或租约到期再显示完成。
            # 仅在确实干过活或显式强制上报 done 时进入绿灯常亮态
            if (rec.had_work or force_done) and not rec.done_pending:
                rec.attention_until = 0.0
                rec.attention_reason = ""
                rec.waiting_on.clear()
                rec.done_pending = True
                rec.done_at = t
                rec.had_work = False

        elif ev == "idle" or (ev == "session_end" and not rec.done_pending and rec.attention_reason != "error"):
            self._sessions.pop(rec.key, None)

        return self._refresh(t)

    def acknowledge(self, seq: int | None = None) -> bool:
        """只确认屏幕上的一条结果，过期或重复的点按不影响新任务。"""
        if seq is not None and seq != self._seq:
            return False
        if self._last_snapshot["state"] not in ("done", "error"):
            return False
        rec = self._sessions[self._selected]
        rec.done_pending = False
        rec.attention_until = 0
        rec.attention_reason = ""
        _, changed = self._refresh(self._now())
        return changed

    def sweep(self) -> tuple[dict, bool]:
        """清理超时租约与僵尸会话。"""
        t = self._now()
        to_delete: list[str] = []
        for key, rec in self._sessions.items():
            # 清理过期子代理
            expired_subs = [sid for sid, sub in rec.subagents.items() if sub.lease_until <= t]
            for sid in expired_subs:
                rec.subagents.pop(sid, None)
            if rec.active_until <= t:
                rec.active_until = 0.0
            if rec.attention_until <= t:
                rec.attention_until = 0.0
                rec.attention_reason = ""
                rec.waiting_on.clear()
            if (
                not rec.done_pending
                and rec.active_until == 0.0
                and rec.attention_until == 0.0
                and not rec.subagents
                and (t - rec.last_seen_at) >= self._retained_session_s
            ):
                to_delete.append(key)
        for key in to_delete:
            self._sessions.pop(key, None)
        return self._refresh(t)

    def snapshot(self) -> dict:
        snap = dict(self._last_snapshot)
        snap["elapsed"] = max(0, int(self._now()) - snap["since"]) if snap["state"] == "working" else 0
        return snap

    def _session_state(self, rec: SessionRecord, t: float) -> str:
        if rec.attention_until > t:
            return "error" if rec.attention_reason == "error" else "waiting"
        if rec.active_until > t or any(sub.lease_until > t for sub in rec.subagents.values()):
            return "working"
        if rec.done_pending:
            return "done"
        return "idle"

    def _compute_snapshot(self, t: float) -> dict:
        best_state = "idle"
        best_rec: SessionRecord | None = None
        active_count = 0
        pending_count = 0

        for rec in self._sessions.values():
            st = self._session_state(rec, t)
            if st == "done":
                pending_count += 1
            if st in ("working", "waiting", "error"):
                active_count += 1
            if PRIORITY[st] > PRIORITY[best_state]:
                best_state = st
                best_rec = rec
            elif PRIORITY[st] == PRIORITY[best_state] and st != "idle":
                if best_rec is None or rec.last_seen_at > best_rec.last_seen_at:
                    best_rec = rec

        self._selected = best_rec.key if best_rec else None
        if best_rec is None or best_state == "idle":
            return {
                "state": "idle",
                "agent": "",
                "title": "",
                "active": 0,
                "since": 0,
                "seq": self._seq,
            }

        since = int(best_rec.done_at if best_state == "done" else (best_rec.started_at or best_rec.last_seen_at))
        return {
            "state": best_state,
            "agent": best_rec.agent,
            "title": best_rec.title,
            "active": active_count or pending_count,
            "since": since,
            "seq": self._seq,
        }

    def _refresh(self, t: float) -> tuple[dict, bool]:
        previous_key = self._selected
        nxt = self._compute_snapshot(t)
        prev = self._last_snapshot
        changed = previous_key != self._selected or any(
            nxt[k] != prev[k] for k in ("state", "agent", "title", "active", "since")
        )
        if changed:
            self._seq += 1
            nxt["seq"] = self._seq
            self._last_snapshot = nxt
        return self.snapshot(), changed
