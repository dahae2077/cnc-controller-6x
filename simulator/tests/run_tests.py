#!/usr/bin/env python3
"""
grblHAL Simulator PC 기반 시나리오/회귀 테스트 자동 실행기.
TCP 소켓(-p)으로 grblHAL_sim.exe와 통신하여 시나리오를 검증한다.
사용법:
  python simulator/tests/run_tests.py [--sim simulator/build/grblHAL_sim.exe]
"""

import argparse
import json
import os
import socket
import subprocess
import sys
import time
from pathlib import Path


def _read_until(sock: socket.socket, timeout: float, stop_tokens: tuple[str, ...]) -> list[str]:
    sock.settimeout(0.05)
    buf = ""
    lines: list[str] = []
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            chunk = sock.recv(4096)
            if not chunk:
                break
            buf += chunk.decode("utf-8", errors="replace")
            while "\n" in buf:
                line, buf = buf.split("\n", 1)
                line = line.strip("\r \t")
                if not line:
                    continue
                lines.append(line)
                if stop_tokens and any(line == tok or line.startswith(tok) for tok in stop_tokens):
                    return lines
        except socket.timeout:
            continue
    if buf.strip():
        lines.append(buf.strip())
    return lines


def send_line(sock: socket.socket, cmd: str, timeout: float = 2.0) -> list[str]:
    """G-code 또는 시스템 명령을 전송하고 응답을 수집한다."""
    if cmd in ("?", "!", "~", "\x18", "\x85", "\x84"):
        sock.sendall(cmd.encode("latin-1"))
        stop = ("Grbl",) if cmd == "\x18" else ()
        return _read_until(sock, timeout=0.35, stop_tokens=("<",) + stop)

    if cmd and all(0x80 <= ord(c) <= 0xBF for c in cmd):  # 실시간 명령 (응답 없음)
        sock.sendall(cmd.encode("latin-1"))
        return _read_until(sock, timeout=0.15, stop_tokens=())

    sock.sendall((cmd + "\n").encode("ascii"))
    return _read_until(sock, timeout=timeout, stop_tokens=("ok", "error:", "ALARM:"))


def _connect_with_retry(host: str, port: int, timeout: float = 3.0) -> socket.socket:
    deadline = time.monotonic() + timeout
    last_err: Exception | None = None
    while time.monotonic() < deadline:
        try:
            s = socket.create_connection((host, port), timeout=0.5)
            return s
        except OSError as e:
            last_err = e
            time.sleep(0.05)
    raise RuntimeError(f"Failed to connect to {host}:{port}: {last_err}")


def run_scenario(sim_path: Path, scenario_path: Path, env: dict[str, str], port: int) -> bool:
    """단일 JSON 시나리오 파일을 실행하고 모든 step의 기대 패턴을 검증한다."""
    data = json.loads(scenario_path.read_text(encoding="utf-8"))
    name = data.get("name", scenario_path.name)
    steps = data.get("steps", [])

    proc = subprocess.Popen(
        [str(sim_path), "-n", "-t", "0", "-p", str(port)],
        stdin=subprocess.DEVNULL,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        env=env,
    )

    sock: socket.socket | None = None
    try:
        sock = _connect_with_retry("127.0.0.1", port, timeout=3.0)
        # 초기 배너 대기
        _read_until(sock, timeout=0.8, stop_tokens=("Grbl",))

        for idx, step in enumerate(steps, start=1):
            cmd = step["send"]
            if cmd == "\\x18":
                cmd = "\x18"
            elif cmd == "\\x85":
                cmd = "\x85"
            elif cmd == "\\x84":
                cmd = "\x84"
            expect_any = step.get("expect_any", ["ok"])
            delay = step.get("delay_s", 0.0)
            if delay > 0:
                time.sleep(delay)

            responses = send_line(sock, cmd, timeout=step.get("timeout_s", 2.0))
            joined = "\n".join(responses)
            matched = any(exp in joined for exp in expect_any)
            if not matched:
                print(f"[FAIL] {name} (step {idx}: {cmd!r})")
                print(f"  expected any of: {expect_any}")
                print(f"  actual output  : {responses}")
                return False

        print(f"[PASS] {name} ({len(steps)} steps)")
        return True
    finally:
        if sock is not None:
            sock.close()
        proc.terminate()
        try:
            proc.wait(timeout=2.0)
        except subprocess.TimeoutExpired:
            proc.kill()


def main() -> int:
    parser = argparse.ArgumentParser(description="Run grblHAL Simulator regression scenarios.")
    parser.add_argument(
        "--sim",
        default="simulator/build/grblHAL_sim.exe",
        help="Path to grblHAL_sim executable",
    )
    parser.add_argument(
        "--scenarios",
        default="simulator/tests/scenarios",
        help="Directory containing scenario JSON files",
    )
    parser.add_argument("--port", type=int, default=23232, help="Base TCP port for simulator")
    args = parser.parse_args()

    sim_path = Path(args.sim)
    if not sim_path.exists():
        print(f"[ERROR] Simulator binary not found: {sim_path}")
        print("Build it first with CMake (e.g. cmake -S simulator -B simulator/build && cmake --build simulator/build).")
        return 2

    env = os.environ.copy()
    mingw_bin = r"C:\Tools\mingw64\bin"
    if os.path.isdir(mingw_bin) and mingw_bin not in env.get("PATH", ""):
        env["PATH"] = mingw_bin + os.pathsep + env.get("PATH", "")

    scenario_dir = Path(args.scenarios)
    files = sorted(scenario_dir.glob("*.json"))
    if not files:
        print(f"[ERROR] No scenario files found in {scenario_dir}")
        return 2

    passed = 0
    for idx, f in enumerate(files):
        if run_scenario(sim_path, f, env, args.port + idx):
            passed += 1

    print(f"\nSummary: {passed}/{len(files)} scenarios passed.")
    return 0 if passed == len(files) else 1


if __name__ == "__main__":
    sys.exit(main())
