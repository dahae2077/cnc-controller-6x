add_library(misc_plugins INTERFACE)

target_sources(misc_plugins INTERFACE
 ${CMAKE_CURRENT_LIST_DIR}/io/eventout.c
 ${CMAKE_CURRENT_LIST_DIR}/motion/feed_override_m220.c
 ${CMAKE_CURRENT_LIST_DIR}/io/fnc_expander.c
 ${CMAKE_CURRENT_LIST_DIR}/io/hc595.c
 ${CMAKE_CURRENT_LIST_DIR}/motion/homing_pulloff.c
 ${CMAKE_CURRENT_LIST_DIR}/io/mcp23017.c
 ${CMAKE_CURRENT_LIST_DIR}/io/pca9654e.c
 ${CMAKE_CURRENT_LIST_DIR}/io/mcp3221.c
 ${CMAKE_CURRENT_LIST_DIR}/io/mcp4725.c
 ${CMAKE_CURRENT_LIST_DIR}/ui/rgb_led_m150.c
 ${CMAKE_CURRENT_LIST_DIR}/tooling/tooltable.c
)

target_include_directories(misc_plugins INTERFACE ${CMAKE_CURRENT_LIST_DIR})
