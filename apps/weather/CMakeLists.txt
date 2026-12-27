# figOS-CN 修改：天气选址和双语界面。
# Weather: an app on figOS's API (sys/figos.h) and nothing else.
idf_component_register(SRCS "weather.c" "location.c" "weather_icon.c" INCLUDE_DIRS "." REQUIRES figos)
