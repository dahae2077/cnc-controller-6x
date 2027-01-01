#!/usr/bin/env python3
"""
W5500 / Telnet 장시간 안정성 모니터링 스크립트.
실보드에 주기적으로 상태(?)와 진단($I / [WIZDIAG:...])을 조회하고,
응답 지연(RTT), 재연결 횟수, sr/ok/fail/drp 카운터 변화량을 기록한다.

사용 예시:
  python tools/monitor_wizdiag.py --host 192.168.0.32 --port 23 --duration 3600 --interval 30
  python tools/monitor_wizdiag.py --scan --duration 300 --interval 10
"""

from __future__ import annotations

import argparse
import csv
import datetime as dt
import re
import socket
import sys
import time
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))


def parse_wizdiag(text: str) -> dict[str, str]:
    m = re.search(r"\[WIZDIAG:([^\]]+)\]", text)
    if not m:
        return {}
    return dict(kv.split("=", 1) for kv in m.group(1).split(",") if "=" in kv)


def discover_board() -> tuple[str, int]:
    import scan_grblhal  # type: ignore

    found = scan_grblhal.scan() if hasattr(scan_grblhal, "scan") else []
    if not found:
        raise RuntimeError("No grblHAL board discovered via scan_grblhal.py")
    ip = found[0].get("ip") or found[0].get("IP")
    port = int(found[0].get("port", 23))
    return str(ip), port


def connect(host: str, port: int, timeout: float = 3.0) -> socket.socket:
    s = socket.create_connection((host, port), timeout=timeout)
    s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    s.settimeout(0.3)
    time.sleep(0.1)
    try:
        s.recv(4096)
    except OSError:
        pass
    return s


def query_status_and_diag(sock: socket.socket, timeout: float = 2.0) -> tuple[str, dict[str, str], float]:
    t0 = time.monotonic()
    sock.sendall(b"?$I\n")
    buf = ""
    sock.settimeout(0.2)
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            chunk = sock.recv(4096)
            if not chunk:
                raise ConnectionError("peer closed connection (FIN)")
            buf += chunk.decode("utf-8", errors="replace")
            if "[WIZDIAG:" in buf and "\nok" in buf.replace("\r\n", "\n"):
                break
        except socket.timeout:
            continue
    rtt_ms = (time.monotonic() - t0) * 1000.0
    status = ""
    for line in buf.replace("\r\n", "\n").splitlines():
        if line.startswith("<"):
            status = line.split("|", 1)[0][1:]
            break
    return status, parse_wizdiag(buf), rtt_ms


def main() -> int:
    parser = argparse.ArgumentParser(description="Long-term W5500/Telnet WIZDIAG monitor")
    parser.add_argument("--host", default="192.168.0.32", help="Controller IP")
    parser.add_argument("--port", type=int, default=23, help="Telnet port (default: 23)")
    parser.add_argument("--duration", type=float, default=60.0, help="Total duration in seconds")
    parser.add_argument("--interval", type=float, default=10.0, help="Poll interval in seconds")
    parser.add_argument("--csv", default="", help="Optional CSV output path")
    parser.add_argument("--keep-session", action="store_true", help="Keep a single TCP session open")
    args = parser.parse_args()

    writer = None
    csv_file = None
    if args.csv:
        out_path = Path(args.csv)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        csv_file = out_path.open("w", newline="", encoding="utf-8")
        writer = csv.writer(csv_file)
        writer.writerow(["timestamp", "elapsed_s", "rtt_ms", "state", "sr", "ok", "fail", "drp", "lsr", "lv", "lnk", "tel", "nip", "error"])

    sock: socket.socket | None = None
    prev_diag: dict[str, str] = {}
    reconnects = 0
    errors = 0
    t_start = time.monotonic()
    t_end = t_start + args.duration

    print(f"Monitoring {args.host}:{args.port} for {args.duration:.0f}s (interval={args.interval:.1f}s, keep_session={args.keep_session})")
    try:
        while True:
            now_mono = time.monotonic()
            elapsed = now_mono - t_start
            ts = dt.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
            err_msg = ""
            state = ""
            diag: dict[str, str] = {}
            rtt_ms = -1.0

            try:
                if sock is None:
                    sock = connect(args.host, args.port)
                    if elapsed > 0.5:
                        reconnects += 1
                state, diag, rtt_ms = query_status_and_diag(sock)
                if not diag:
                    raise TimeoutError("no WIZDIAG received")
            except Exception as e:
                errors += 1
                err_msg = str(e)
                if sock is not None:
                    try:
                        sock.close()
                    except OSError:
                        pass
                    sock = None

            if not args.keep_session and sock is not None:
                try:
                    sock.close()
                except OSError:
                    pass
                sock = None

            delta_note = ""
            if diag and prev_diag:
                deltas = []
                for k in ("sr", "ok", "fail", "drp"):
                    if k in diag and k in prev_diag:
                        d = int(diag[k]) - int(prev_diag[k])
                        if d != 0:
                            deltas.append(f"{k}+{d}")
                if deltas:
                    delta_note = " ALERT[" + ",".join(deltas) + "]"
            if diag:
                prev_diag = diag

            if err_msg:
                print(f"[{ts}] +{elapsed:6.1f}s ERROR: {err_msg}")
            else:
                print(
                    f"[{ts}] +{elapsed:6.1f}s rtt={rtt_ms:5.1f}ms state={state:<6} "
                    f"sr={diag.get('sr','?')} ok={diag.get('ok','?')} fail={diag.get('fail','?')} "
                    f"drp={diag.get('drp','?')} lsr={diag.get('lsr','?')} lv={diag.get('lv','?')} "
                    f"lnk={diag.get('lnk','?')} nip={diag.get('nip','?')}{delta_note}"
                )

            if writer is not None:
                writer.writerow([
                    ts, f"{elapsed:.1f}", f"{rtt_ms:.1f}", state,
                    diag.get("sr", ""), diag.get("ok", ""), diag.get("fail", ""), diag.get("drp", ""),
                    diag.get("lsr", ""), diag.get("lv", ""), diag.get("lnk", ""), diag.get("tel", ""),
                    diag.get("nip", ""), err_msg,
                ])
                csv_file.flush()

            if time.monotonic() >= t_end:
                break
            sleep_s = min(args.interval, max(0.0, t_end - time.monotonic()))
            if sleep_s > 0:
                time.sleep(sleep_s)
    finally:
        if sock is not None:
            try:
                sock.close()
            except OSError:
                pass
        if csv_file is not None:
            csv_file.close()

    print(f"Done. errors={errors}, reconnects={reconnects}")
    return 0 if errors == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
