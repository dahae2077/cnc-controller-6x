Import("env")
import os

cube_dir = env.PioPlatform().get_package_dir("framework-stm32cubeh7")
if not cube_dir:
    raise RuntimeError("framework-stm32cubeh7 package not found")

lwip_src = os.path.join(cube_dir, "Middlewares", "Third_Party", "LwIP", "src")
lwip_inc = os.path.join(lwip_src, "include")
lwip_sys = os.path.join(cube_dir, "Middlewares", "Third_Party", "LwIP", "system")

env.Append(
    CPPPATH=[
        lwip_inc,
        lwip_sys,
    ]
)

env.BuildSources(
    os.path.join("$BUILD_DIR", "lwip_core"),
    os.path.join(lwip_src, "core"),
    src_filter=["+<*.c>", "+<ipv4/*.c>"],
)

env.BuildSources(
    os.path.join("$BUILD_DIR", "lwip_netif"),
    os.path.join(lwip_src, "netif"),
    src_filter=["+<ethernet.c>"],
)
