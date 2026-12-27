#!/bin/zsh
# 双击启动 figOS 任务灯一键引导与前台服务（不注册开机自启，关闭窗口即停）。
cd "$(dirname "$0")" && exec python3 agent_lamp.py setup
