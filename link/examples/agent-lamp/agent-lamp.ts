// figOS Agent Lamp 自动生成的 pi 扩展。
import type { ExtensionAPI } from "@earendil-works/pi-coding-agent";

export default function (pi: ExtensionAPI) {
  const port = Number(process.env.FIGOS_AGENT_LAMP_PORT || "18765");
  let pending = Promise.resolve();
  let active = false;
  let failed = false;

  // 顺序上报，避免短任务先到达完成事件。只传状态、会话 ID 和工具名。
  function report(session_id: string, event: string, tool_name = "") {
    pending = pending.then(async () => {
      try {
        const response = await fetch(`http://127.0.0.1:${port}/event`, {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ event, agent: "pi", session_id, tool_name }),
          redirect: "error",
          signal: AbortSignal.timeout(500),
        });
        await response.body?.cancel();
      } catch (err) {
        // 任务灯未启动或超时不影响主任务。
        if (!(err instanceof TypeError || err instanceof DOMException)) throw err;
      }
    });
  }

  pi.on("agent_start", (_, ctx) => {
    active = true;
    failed = false;
    report(ctx.sessionManager.getSessionId(), "prompt");
  });
  pi.on("ui_prompt_start", (_, ctx) => {
    if (active) report(ctx.sessionManager.getSessionId(), "waiting");
  });
  pi.on("ui_prompt_end", (_, ctx) => {
    if (active) report(ctx.sessionManager.getSessionId(), "working");
  });
  pi.on("tool_call", (ev, ctx) => {
    report(ctx.sessionManager.getSessionId(), "tool_start", ev.toolName);
  });
  pi.on("tool_execution_end", (ev, ctx) => {
    report(ctx.sessionManager.getSessionId(), ev.isError ? "tool_error" : "tool_end", ev.toolName);
  });
  pi.on("message_end", (ev) => {
    if (ev.message.role === "assistant") failed = ev.message.stopReason === "error";
  });
  // agent_end 后 pi 还可能重试或继续处理排队的消息。
  pi.on("agent_settled", (ev, ctx) => {
    active = false;
    report(ctx.sessionManager.getSessionId(), ev.aborted ? "idle" : failed ? "error" : "done");
  });
  pi.on("session_shutdown", (_, ctx) => {
    report(ctx.sessionManager.getSessionId(), "session_end");
    return pending;
  });
}
