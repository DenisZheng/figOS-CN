# figOS-CN 修改：从默认固件移除界面示例。
idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "."
                       REQUIRES figos timer pomodoro tiles level weather tiltmaze controller notes lamp orbit agentlamp xiaozhi)
