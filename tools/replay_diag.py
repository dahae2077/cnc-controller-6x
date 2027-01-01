#!/usr/bin/env python3
"""
$DIAG 진단 번들 파서 / addr2line 디코더 / 시뮬레이터 Replay 시나리오 변환기.

사용 예시:
  # 실보드에서 직접 수집 후 요약 + 리플레이 JSON 생성
  python tools/replay_diag.py --host 192.168.0.32 --port 23 --elf src/.pio/build/weact_mini_h743_6axis_ota/firmware.elf --out-scenario diag_replay.json

  # 저장된 진단 파일에서 Fault 디코드 + 리플레이 JSON 생성
  python tools/replay_diag.py --input diag.txt --elf src/.pio/build/weact_mini_h743_6axis_ota/firmware.elf --out-scenario diag_replay.json
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import time
from pathlib import Path


def fetch_diag(host: str, port: int) -> str:
    s = socket.create_connection((host, port), timeout=3.0)
    try:
        s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        s.settimeout(0.3)
        time.sleep(0.1)
        try:
            s.recv(4096)
        except OSError:
            pass
        s.sendall(b"$I\n$DIAG\n")
        buf = ""
        end = time.monotonic() + 3.0
        while time.monotonic() < end:
            try:
                chunk = s.recv(4096)
                if not chunk:
                    break
                buf += chunk.decode("utf-8", errors="replace")
                if "[DIAG:STATE=" in buf and buf.replace("\r\n", "\n").rstrip().endswith("ok"):
                    break
            except socket.timeout:
                continue
        return buf
    finally:
        s.close()


def find_addr2line() -> str | None:
    cmd = shutil.which("arm-none-eabi-addr2line")
    if cmd:
        return cmd
    candidate = Path.home() / ".platformio" / "packages" / "toolchain-gccarmnoneeabi" / "bin" / "arm-none-eabi-addr2line.exe"
    return str(candidate) if candidate.exists() else None


def decode_fault(fault_line: str, elf_path: Path | None) -> None:
    print(f"FAULT: {fault_line}")
    if fault_line == "none" or not elf_path or not elf_path.exists():
        return
    addr2line = find_addr2line()
    if not addr2line:
        print("  (arm-none-eabi-addr2line not found)")
        return
    for key in ("pc", "lr"):
        m = re.search(rf"{key}:(0x[0-9A-Fa-f]+)", fault_line)
        if not m:
            continue
        addr = m.group(1)
        if addr == "0x00000000":
            continue
        res = subprocess.run([addr2line, "-e", str(elf_path), "-f", "-C", addr], capture_output=True, text=True)
        if res.returncode == 0:
            lines = [ln.strip() for ln in res.stdout.splitlines() if ln.strip()]
            print(f"  {key.upper()} {addr} -> {' @ '.join(lines)}")


def main() -> int:
    parser = argparse.ArgumentParser(description="Parse $DIAG bundle, decode faults, and build simulator replay JSON.")
    parser.add_argument("--input", default="", help="Path to saved $DIAG text file")
    parser.add_argument("--host", default="", help="Controller IP to fetch $DIAG directly")
    parser.add_argument("--port", type=int, default=23, help="Telnet port (default: 23)")
    parser.add_argument("--elf", default="", help="Matching firmware.elf for addr2line decoding")
    parser.add_argument("--out-scenario", default="", help="Output path for simulator replay JSON")
    args = parser.parse_args()

    if args.input:
        text = Path(args.input).read_text(encoding="utf-8", errors="replace")
    elif args.host:
        text = fetch_diag(args.host, args.port)
    else:
        print("Error: specify either --input or --host", file=sys.stderr)
        return 2

    diag_header = ""
    fault_val = "none"
    state_val = ""
    events: list[str] = []
    cmds: list[str] = []

    for raw in text.replace("\r\n", "\n").splitlines():
        line = raw.strip()
        if line.startswith("[DIAG:VER="):
            diag_header = line
        elif line.startswith("[DIAG:FAULT=") and line.endswith("]"):
            fault_val = line[len("[DIAG:FAULT="):-1]
        elif line.startswith("[DIAG:STATE=") and line.endswith("]"):
            state_val = line[len("[DIAG:STATE="):-1]
        elif line.startswith("[DIAG:EVT=") and line.endswith("]"):
            events.append(line[len("[DIAG:EVT="):-1])
        elif line.startswith("[DIAG:CMD=") and line.endswith("]"):
            cmds.append(line[len("[DIAG:CMD="):-1])

    print(f"HEADER: {diag_header}")
    print(f"STATE : {state_val}")
    decode_fault(fault_val, Path(args.elf) if args.elf else None)
    print(f"EVENTS: {len(events)}")
    for e in events[-15:]:
        print(f"  {e}")
    print(f"CMDS  : {len(cmds)}")
    for c in cmds:
        print(f"  {c}")

    if args.out_scenario:
        steps = [{"send": c, "expect_any": ["ok", "error:", "ALARM:"]} for c in cmds if c]
        scenario = {
            "name": "diag_replay",
            "description": f"Generated from $DIAG ({diag_header})",
            "steps": steps,
        }
        out_path = Path(args.out_scenario)
        out_path.write_text(json.dumps(scenario, ensure_ascii=False, indent=2), encoding="utf-8")
        print(f"Saved replay scenario -> {out_path} ({len(steps)} steps)")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
