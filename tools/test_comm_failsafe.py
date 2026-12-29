#!/usr/bin/env python3
"""
산업용 통신 Fail-Safe 자동화 테스트 러너 (실보드 Telnet / 시뮬레이터 겸용).

문서 매핑: docs/firmware/industrial_comm_failsafe_test_plan_ko.md

사용 예시:
  # 시뮬레이터 대상 전체 안전 검증
  python tools/test_comm_failsafe.py --sim

  # 실보드 자동 탐색 후 검증 (안전 비이동 + 조그 포함)
  python tools/test_comm_failsafe.py --scan

  # 실보드 지정 IP 검증 + 스트레스 100회
  python tools/test_comm_failsafe.py --host 192.168.1.50 --port 8887 --stress 100

  # 실제 모션(G1/M3/M8)이 포함되는 위험 테스트 제외
  python tools/test_comm_failsafe.py --host 192.168.1.50 --no-motion
"""

from __future__ import annotations

import argparse
import os
import socket
import struct
import subprocess
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Callable

SCRIPT_DIR = Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))


@dataclass
class TestResult:
    test_id: str
    name: str
    status: str  # PASS, FAIL, WARN, SKIP
    detail: str = ""


class GrblClient:
    def __init__(self, host: str, port: int, timeout: float = 2.0):
        self.host = host
        self.port = port
        self.timeout = timeout
        self.sock: socket.socket | None = None

    def connect(self, retries: int = 10, delay_s: float = 0.1) -> str:
        last_err: Exception | None = None
        for _ in range(retries):
            try:
                s = socket.create_connection((self.host, self.port), timeout=self.timeout)
                s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                self.sock = s
                return "\n".join(self.read_until(timeout=0.6, stop_tokens=("Grbl",)))
            except OSError as e:
                last_err = e
                time.sleep(delay_s)
        raise RuntimeError(f"Connection failed ({self.host}:{self.port}): {last_err}")

    def close(self, abort_rst: bool = False) -> None:
        if self.sock is None:
            return
        try:
            if abort_rst:
                # SO_LINGER(on=1, linger=0) -> 송신 즉시 TCP RST
                self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
            self.sock.close()
        except OSError:
            pass
        finally:
            self.sock = None

    def send_raw(self, data: bytes) -> None:
        assert self.sock is not None
        self.sock.sendall(data)

    def read_available(self, wait_s: float = 0.1) -> str:
        assert self.sock is not None
        self.sock.settimeout(0.05)
        chunks: list[bytes] = []
        deadline = time.monotonic() + wait_s
        while time.monotonic() < deadline:
            try:
                chunk = self.sock.recv(4096)
                if not chunk:
                    break
                chunks.append(chunk)
            except socket.timeout:
                continue
            except OSError:
                break
        return b"".join(chunks).decode("utf-8", errors="replace")

    def read_until(self, timeout: float = 1.5, stop_tokens: tuple[str, ...] = ()) -> list[str]:
        assert self.sock is not None
        self.sock.settimeout(0.05)
        buf = ""
        lines: list[str] = []
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                chunk = self.sock.recv(4096)
                if not chunk:
                    break
                buf += chunk.decode("utf-8", errors="replace")
                while "\n" in buf:
                    line, buf = buf.split("\n", 1)
                    line = line.strip("\r \t")
                    if not line:
                        continue
                    lines.append(line)
                    if stop_tokens and any(line == t or line.startswith(t) for t in stop_tokens):
                        return lines
            except socket.timeout:
                continue
            except OSError:
                break
        if buf.strip():
            lines.append(buf.strip())
        return lines

    def send_cmd(self, cmd: str, timeout: float = 1.5) -> list[str]:
        self.send_raw((cmd + "\n").encode("ascii"))
        return self.read_until(timeout=timeout, stop_tokens=("ok", "error:", "ALARM:"))

    def query_status(self, timeout: float = 0.5) -> str:
        self.send_raw(b"?")
        lines = self.read_until(timeout=timeout, stop_tokens=("<",))
        for line in lines:
            if line.startswith("<"):
                return line
        return ""

    def soft_reset(self, wait_s: float = 0.25) -> str:
        self.send_raw(b"\x18")
        return "\n".join(self.read_until(timeout=wait_s, stop_tokens=("Grbl",)))


def _state_name(status_line: str) -> str:
    if not status_line.startswith("<"):
        return ""
    inner = status_line[1:].split("|", 1)[0]
    return inner.split(":", 1)[0]


def _ensure_ready(cli: GrblClient) -> None:
    cli.soft_reset(0.25)
    st = _state_name(cli.query_status())
    if st == "Alarm":
        cli.send_cmd("$X", timeout=1.0)
    cli.send_cmd("G90 G21", timeout=1.0)


def _fresh_client(host: str, port: int) -> GrblClient:
    cli = GrblClient(host, port)
    cli.connect(retries=15, delay_s=0.1)
    return cli


def _run_case(test_id: str, name: str, fn: Callable[[], TestResult]) -> TestResult:
    try:
        return fn()
    except Exception as e:  # noqa: BLE001
        return TestResult(test_id, name, "FAIL", f"exception: {e}")


def test_com_pkt_02_segmentation(host: str, port: int) -> TestResult:
    cli = _fresh_client(host, port)
    try:
        _ensure_ready(cli)
        payload = b"G90 G21\r\n"
        for b in payload:
            cli.send_raw(bytes([b]))
            time.sleep(0.01)
        resp = cli.read_until(timeout=1.5, stop_tokens=("ok", "error:"))
        if any(line == "ok" for line in resp):
            return TestResult("COM-PKT-02", "1-byte TCP segmentation + CRLF split", "PASS", f"resp={resp}")
        return TestResult("COM-PKT-02", "1-byte TCP segmentation + CRLF split", "FAIL", f"resp={resp}")
    finally:
        cli.close()


def test_com_pkt_03_coalesced_rt(host: str, port: int) -> TestResult:
    cli = _fresh_client(host, port)
    try:
        _ensure_ready(cli)
        # 단일 패킷에 일반 명령 + Soft Reset(0x18) 병합
        cli.send_raw(b"G90\nG21\n\x18")
        out = cli.read_available(wait_s=0.45)
        st = _state_name(cli.query_status())
        if "Grbl" in out and st in ("Idle", "Alarm"):
            return TestResult("COM-PKT-03", "Coalesced commands + RT reset", "PASS", f"state={st}")
        return TestResult("COM-PKT-03", "Coalesced commands + RT reset", "FAIL", f"state={st}, out={out!r}")
    finally:
        cli.close()


def test_com_pkt_04_iac_noise(host: str, port: int) -> TestResult:
    cli = _fresh_client(host, port)
    try:
        _ensure_ready(cli)
        # Telnet IAC(0xFF 0xF4, 0xFF 0xFB 0x01) + 비ASCII 노이즈 주입 후 복구
        noise = bytes([0xFF, 0xF4, 0xFF, 0xFB, 0x01, 0x00, 0x07, 0xFE, 0x80]) + b"\n"
        cli.send_raw(noise)
        time.sleep(0.15)
        cli.soft_reset(0.3)
        st = _state_name(cli.query_status())
        if st in ("Idle", "Alarm"):
            return TestResult("COM-PKT-04", "Telnet IAC & binary noise resilience", "PASS", f"recovered state={st}")
        return TestResult("COM-PKT-04", "Telnet IAC & binary noise resilience", "FAIL", f"state={st}")
    finally:
        cli.close()


def test_com_pkt_05_long_line(host: str, port: int) -> TestResult:
    cli = _fresh_client(host, port)
    try:
        _ensure_ready(cli)
        cli.send_raw(b"X" * 2048)
        time.sleep(0.15)
        cli.send_raw(b"\n")
        resp = cli.read_until(timeout=1.5, stop_tokens=("error:", "ok", "ALARM:"))
        cli.soft_reset(0.3)
        st = _state_name(cli.query_status())
        if any("error:" in r for r in resp) and st in ("Idle", "Alarm"):
            return TestResult("COM-PKT-05", "Overlong line flood (2048B) + RT recovery", "PASS", f"resp={resp[:2]}, state={st}")
        if st in ("Idle", "Alarm"):
            return TestResult("COM-PKT-05", "Overlong line flood (2048B) + RT recovery", "WARN", f"resp={resp[:2]}, state={st}")
        return TestResult("COM-PKT-05", "Overlong line flood (2048B) + RT recovery", "FAIL", f"resp={resp[:2]}, state={st}")
    finally:
        cli.close()


def test_com_pkt_01_backpressure_rt(host: str, port: int) -> TestResult:
    cli = _fresh_client(host, port)
    try:
        _ensure_ready(cli)
        # RX 백프레셔 유도: 32개 무해한 주석/빈 명령 연속 전송 후 즉시 0x18
        burst = (b"(BACKPRESSURE_FILL_PACKET_0123456789ABCDEF)\n") * 32
        cli.send_raw(burst)
        time.sleep(0.05)
        cli.send_raw(b"\x18")
        out = cli.read_available(wait_s=0.6)
        st = _state_name(cli.query_status(timeout=0.8))
        if st in ("Idle", "Alarm"):
            return TestResult("COM-PKT-01", "RX burst backpressure + RT reset survival", "PASS", f"state={st}, rx={len(out)}B")
        return TestResult("COM-PKT-01", "RX burst backpressure + RT reset survival", "FAIL", f"state={st}, rx={len(out)}B")
    finally:
        cli.close()


def test_com_tcp_06_tx_leak_after_rst(host: str, port: int, is_sim: bool) -> TestResult:
    if is_sim:
        return TestResult("COM-TCP-06", "No stale TX leak after RST", "SKIP", "simulator accepts a single TCP session per process; run on real board")
    cli1 = _fresh_client(host, port)
    try:
        _ensure_ready(cli1)
        cli1.send_raw(b"$$\n")
        time.sleep(0.01)
        cli1.close(abort_rst=True)
    finally:
        cli1.close()

    time.sleep(0.25)
    cli2 = _fresh_client(host, port)
    try:
        initial = cli2.read_available(wait_s=0.35)
        # 이전 세션의 $$ 응답("$0=", "$10=" 등)이 새 세션 시작에 섞여 나오는지 감지 (M-11)
        if "$0=" in initial or "$1=" in initial or "$10=" in initial:
            return TestResult("COM-TCP-06", "No stale TX leak after RST", "WARN", f"stale TX leaked: {initial[:120]!r}")
        return TestResult("COM-TCP-06", "No stale TX leak after RST", "PASS", "clean initial stream")
    finally:
        cli2.close()


def test_com_tcp_01_jog_deadman(host: str, port: int, is_sim: bool) -> TestResult:
    if is_sim:
        return TestResult("COM-TCP-01", "Jog RX dead-man watchdog (1.5s/2.0s)", "SKIP", "simulator has no TELNETD timer; run on real board")
    cli = _fresh_client(host, port)
    try:
        _ensure_ready(cli)
        resp = cli.send_cmd("$J=G91 X100 F300", timeout=1.0)
        if not any(r == "ok" for r in resp):
            return TestResult("COM-TCP-01", "Jog RX dead-man watchdog (1.5s/2.0s)", "WARN", f"jog rejected: {resp}")
        # 하트비트(?) 전송 중단 -> 2.6초 후 Jog 자동 취소 확인
        time.sleep(2.6)
        st = _state_name(cli.query_status(timeout=0.8))
        if st == "Idle":
            return TestResult("COM-TCP-01", "Jog RX dead-man watchdog (1.5s/2.0s)", "PASS", "auto-cancelled to Idle")
        cli.send_raw(b"\x85")
        return TestResult("COM-TCP-01", "Jog RX dead-man watchdog (1.5s/2.0s)", "FAIL", f"still in state={st} after 2.6s silence")
    finally:
        cli.close()


def test_com_tcp_03_rst_during_jog(host: str, port: int, is_sim: bool) -> TestResult:
    if is_sim:
        return TestResult("COM-TCP-03", "TCP RST during jog stops motion", "SKIP", "run on real board (Telnet)")
    cli1 = _fresh_client(host, port)
    try:
        _ensure_ready(cli1)
        resp = cli1.send_cmd("$J=G91 X100 F300", timeout=1.0)
        if not any(r == "ok" for r in resp):
            return TestResult("COM-TCP-03", "TCP RST during jog stops motion", "WARN", f"jog rejected: {resp}")
        time.sleep(0.1)
        cli1.close(abort_rst=True)
    finally:
        cli1.close()

    time.sleep(0.35)
    cli2 = _fresh_client(host, port)
    try:
        st = _state_name(cli2.query_status(timeout=0.8))
        if st in ("Idle", "Alarm"):
            return TestResult("COM-TCP-03", "TCP RST during jog stops motion", "PASS", f"state after reconnect={st}")
        cli2.send_raw(b"\x85")
        return TestResult("COM-TCP-03", "TCP RST during jog stops motion", "FAIL", f"state after reconnect={st}")
    finally:
        cli2.close()


def test_com_tcp_07_hold_no_auto_resume(host: str, port: int, is_sim: bool) -> TestResult:
    if is_sim:
        return TestResult("COM-TCP-07", "Hold state does not auto-resume on reconnect", "SKIP", "simulator closes single session differently")
    cli1 = _fresh_client(host, port)
    try:
        _ensure_ready(cli1)
        cli1.send_cmd("G1 X50 F120", timeout=1.0)
        time.sleep(0.1)
        cli1.send_raw(b"!")
        time.sleep(0.15)
        st1 = _state_name(cli1.query_status(timeout=0.5))
        cli1.close(abort_rst=True)
    finally:
        cli1.close()

    time.sleep(0.35)
    cli2 = _fresh_client(host, port)
    try:
        st2 = _state_name(cli2.query_status(timeout=0.8))
        if st2 in ("Hold", "Door", "Alarm", "Idle"):
            return TestResult("COM-TCP-07", "Hold state does not auto-resume on reconnect", "PASS", f"before={st1}, after={st2}")
        return TestResult("COM-TCP-07", "Hold state does not auto-resume on reconnect", "FAIL", f"before={st1}, after={st2} (auto-resumed!)")
    finally:
        cli2.close()


def test_com_sec_01_single_client(host: str, port: int, is_sim: bool) -> TestResult:
    if is_sim:
        return TestResult("COM-SEC-01", "Reject second concurrent client", "SKIP", "simulator TCP stub differs from W5500 telnetd")
    cli1 = _fresh_client(host, port)
    cli2: GrblClient | None = None
    try:
        _ensure_ready(cli1)
        cli2 = GrblClient(host, port, timeout=0.8)
        try:
            cli2.connect(retries=1, delay_s=0.05)
            # 접속이 열렸더라도 명령 응답이 없거나 즉시 닫히는지 확인
            cli2.send_raw(b"?")
            out2 = cli2.read_available(wait_s=0.3)
            if "<" in out2:
                return TestResult("COM-SEC-01", "Reject second concurrent client", "FAIL", f"second client got status: {out2!r}")
            return TestResult("COM-SEC-01", "Reject second concurrent client", "PASS", "second client blocked/silent")
        except Exception:
            return TestResult("COM-SEC-01", "Reject second concurrent client", "PASS", "second client connection rejected")
    finally:
        if cli2 is not None:
            cli2.close()
        cli1.close()


def test_com_sec_03_ota_blocked_while_moving(host: str, port: int) -> TestResult:
    cli = _fresh_client(host, port)
    try:
        _ensure_ready(cli)
        resp_j = cli.send_cmd("$J=G91 X30 F300", timeout=1.0)
        if not any(r == "ok" for r in resp_j):
            return TestResult("COM-SEC-03", "Reject $OTA:BEGIN during motion", "WARN", f"jog rejected: {resp_j}")
        ota_resp = cli.send_cmd("$OTA:BEGIN size=1024 sha256=" + ("0" * 64), timeout=1.0)
        cli.send_raw(b"\x85")
        joined = " ".join(ota_resp)
        if "error:" in joined or "ERR" in joined or "BUSY" in joined:
            return TestResult("COM-SEC-03", "Reject $OTA:BEGIN during motion", "PASS", f"resp={ota_resp[:2]}")
        return TestResult("COM-SEC-03", "Reject $OTA:BEGIN during motion", "FAIL", f"unexpected resp={ota_resp}")
    finally:
        cli.close()


def test_com_rec_03_reconnect_stress(host: str, port: int, cycles: int, is_sim: bool) -> TestResult:
    if is_sim:
        return TestResult("COM-REC-03", f"Reconnect stress ({cycles} cycles)", "SKIP", "simulator accepts a single TCP session per process; run on real board")
    for i in range(1, cycles + 1):
        cli = _fresh_client(host, port)
        try:
            st = _state_name(cli.query_status(timeout=0.8))
            if not st:
                return TestResult("COM-REC-03", f"Reconnect stress ({cycles} cycles)", "FAIL", f"no status at cycle {i}")
            cli.close(abort_rst=(i % 2 == 0))
        finally:
            cli.close()
        time.sleep(0.05)
    return TestResult("COM-REC-03", f"Reconnect stress ({cycles} cycles)", "PASS", f"completed {cycles}/{cycles}")


def discover_board() -> tuple[str, int]:
    import scan_grblhal  # type: ignore

    devices = scan_grblhal.scan(timeout=2.0, retries=2)
    if not devices:
        raise RuntimeError("No grblHAL controller found via UDP discovery.")
    dev = devices[0]
    ip = dev["ip"]
    port = int(dev.get("telnet") or 8887)
    return ip, port


def start_simulator(sim_path: Path, port: int) -> subprocess.Popen[bytes]:
    env = os.environ.copy()
    mingw_bin = r"C:\Tools\mingw64\bin"
    if os.path.isdir(mingw_bin) and mingw_bin not in env.get("PATH", ""):
        env["PATH"] = mingw_bin + os.pathsep + env.get("PATH", "")
    return subprocess.Popen(
        [str(sim_path), "-n", "-t", "0", "-p", str(port)],
        stdin=subprocess.DEVNULL,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        env=env,
    )


def main() -> int:
    parser = argparse.ArgumentParser(description="Industrial communication fail-safe test runner")
    parser.add_argument("--host", help="Target controller IP/hostname")
    parser.add_argument("--port", type=int, default=8887, help="Telnet port (default: 8887)")
    parser.add_argument("--scan", action="store_true", help="Auto-discover board via UDP broadcast")
    parser.add_argument("--sim", action="store_true", help="Run against local grblHAL_sim.exe")
    parser.add_argument("--sim-path", default="simulator/build/grblHAL_sim.exe", help="Path to simulator binary")
    parser.add_argument("--no-motion", action="store_true", help="Skip tests that command jog/cycle motion")
    parser.add_argument("--stress", type=int, default=15, help="Reconnect stress cycle count (default: 15)")
    args = parser.parse_args()

    proc: subprocess.Popen[bytes] | None = None
    is_sim = args.sim

    try:
        if args.sim:
            sim_path = Path(args.sim_path)
            if not sim_path.exists():
                print(f"[ERROR] Simulator not found: {sim_path}")
                return 2
            host, port = "127.0.0.1", 23299
            proc = start_simulator(sim_path, port)
            time.sleep(0.25)
        elif args.scan:
            host, port = discover_board()
            print(f"[INFO] Discovered controller: {host}:{port}")
        elif args.host:
            host, port = args.host, args.port
        else:
            parser.error("Specify one of --host <ip>, --scan, or --sim")

        results: list[TestResult] = []
        tests: list[tuple[str, str, Callable[[], TestResult]]] = [
            ("COM-PKT-02", "1-byte TCP segmentation", lambda: test_com_pkt_02_segmentation(host, port)),
            ("COM-PKT-03", "Coalesced commands + RT reset", lambda: test_com_pkt_03_coalesced_rt(host, port)),
            ("COM-PKT-04", "Telnet IAC & binary noise", lambda: test_com_pkt_04_iac_noise(host, port)),
            ("COM-PKT-05", "Overlong line flood (2048B)", lambda: test_com_pkt_05_long_line(host, port)),
            ("COM-PKT-01", "RX burst backpressure + RT reset", lambda: test_com_pkt_01_backpressure_rt(host, port)),
            ("COM-TCP-06", "No stale TX leak after RST", lambda: test_com_tcp_06_tx_leak_after_rst(host, port, is_sim)),
            ("COM-SEC-01", "Single-client lock", lambda: test_com_sec_01_single_client(host, port, is_sim)),
        ]
        if not args.no_motion:
            tests.extend([
                ("COM-TCP-01", "Jog RX dead-man watchdog", lambda: test_com_tcp_01_jog_deadman(host, port, is_sim)),
                ("COM-TCP-03", "TCP RST during jog", lambda: test_com_tcp_03_rst_during_jog(host, port, is_sim)),
                ("COM-TCP-07", "Hold no auto-resume", lambda: test_com_tcp_07_hold_no_auto_resume(host, port, is_sim)),
                ("COM-SEC-03", "OTA blocked during motion", lambda: test_com_sec_03_ota_blocked_while_moving(host, port)),
            ])
        tests.append(
            ("COM-REC-03", f"Reconnect stress ({args.stress}x)", lambda: test_com_rec_03_reconnect_stress(host, port, args.stress, is_sim))
        )

        for test_id, name, fn in tests:
            res = _run_case(test_id, name, fn)
            results.append(res)
            print(f"[{res.status:4s}] {res.test_id:<10s} {res.name} :: {res.detail}")

        failed = sum(1 for r in results if r.status == "FAIL")
        passed = sum(1 for r in results if r.status == "PASS")
        warned = sum(1 for r in results if r.status == "WARN")
        skipped = sum(1 for r in results if r.status == "SKIP")
        print(f"\nSummary: PASS={passed}, FAIL={failed}, WARN={warned}, SKIP={skipped} (total={len(results)})")
        return 0 if failed == 0 else 1
    finally:
        if proc is not None:
            proc.terminate()
            try:
                proc.wait(timeout=2.0)
            except subprocess.TimeoutExpired:
                proc.kill()


if __name__ == "__main__":
    raise SystemExit(main())
