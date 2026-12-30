#!/usr/bin/env python3
"""
로컬 디렉터리(manifest.json + firmware-app.bin) 기반 실보드/시뮬레이터 OTA 실증 CLI 도구.

명세 원본: docs/firmware/ota_protocol_spec.md (v1.1.0)
GitHub Releases 없이 로컬 경로의 패키지를 직접 보드(TCP :8887)에 주입해
정상 업데이트(BEGIN/DATA/END/APPLY/CONFIRM), 수동 롤백(ROLLBACK),
자동 롤백(--no-confirm → IWDG 3회 초과)을 검증합니다.
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import json
import socket
import sys
import time
import zlib
from pathlib import Path
from typing import Tuple, List

SLOT_SIZE_BYTES = 524288
DEFAULT_PORT = 8887
DEFAULT_CHUNK_BYTES = 512
CHUNK_RETRIES = 5
CHUNK_ACK_TIMEOUT_S = 3.0
RECONNECT_TIMEOUT_S = 25.0
POST_BOOT_STABILIZE_S = 2.0


def crc32_hex(data: bytes) -> str:
    return f"{zlib.crc32(data) & 0xFFFFFFFF:08x}"


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest().lower()


def load_local_package(package_dir: Path) -> Tuple[dict, Path, bytes, str]:
    manifest_path = package_dir / "manifest.json"
    if not manifest_path.is_file():
        raise FileNotFoundError(f"manifest.json을 찾을 수 없습니다: {manifest_path}")

    manifest_sha_path = package_dir / "manifest.json.sha256"
    raw_manifest = manifest_path.read_bytes()
    if manifest_sha_path.is_file():
        expected = manifest_sha_path.read_text(encoding="utf-8").strip().split()[0].lower()
        actual = hashlib.sha256(raw_manifest).hexdigest().lower()
        if actual != expected:
            raise ValueError(f"manifest.json SHA-256 불일치: actual={actual} expected={expected}")

    manifest = json.loads(raw_manifest.decode("utf-8"))
    app_info = manifest["appBin"]
    app_path = package_dir / app_info["name"]
    if not app_path.is_file():
        raise FileNotFoundError(f"펌웨어 바이너리를 찾을 수 없습니다: {app_path}")

    data = app_path.read_bytes()
    if len(data) != int(app_info["sizeBytes"]):
        raise ValueError(f"크기 불일치: actual={len(data)} manifest={app_info['sizeBytes']}")
    if len(data) == 0 or len(data) > SLOT_SIZE_BYTES:
        raise ValueError(f"슬롯 크기 한도 초과: {len(data)} / {SLOT_SIZE_BYTES}")

    actual_sha = hashlib.sha256(data).hexdigest().lower()
    expected_sha = str(app_info["sha256"]).lower()
    if actual_sha != expected_sha:
        raise ValueError(f"firmware SHA-256 불일치: actual={actual_sha} manifest={expected_sha}")

    return manifest, app_path, data, actual_sha


class TcpGrblClient:
    def __init__(self, host: str, port: int, timeout: float = 5.0):
        self.host = host
        self.port = port
        self.timeout = timeout
        self.sock: socket.socket | None = None
        self._buf = b""

    def connect(self) -> None:
        self.close()
        s = socket.create_connection((self.host, self.port), timeout=self.timeout)
        s.settimeout(self.timeout)
        self.sock = s
        self._buf = b""
        # 배너 등 초기 대기 데이터 비우기
        self._drain_banner()

    def close(self) -> None:
        if self.sock is not None:
            try:
                self.sock.close()
            except OSError:
                pass
            self.sock = None

    def _drain_banner(self) -> None:
        assert self.sock is not None
        self.sock.settimeout(0.3)
        try:
            while True:
                data = self.sock.recv(4096)
                if not data:
                    break
        except OSError:
            pass
        finally:
            self.sock.settimeout(self.timeout)

    def _readline(self, timeout: float) -> str:
        assert self.sock is not None
        deadline = time.monotonic() + timeout
        while True:
            nl = self._buf.find(b"\n")
            if nl >= 0:
                raw = self._buf[:nl]
                self._buf = self._buf[nl + 1:]
                return raw.decode("utf-8", errors="replace").rstrip("\r")
            rem = deadline - time.monotonic()
            if rem <= 0:
                raise TimeoutError(f"응답 시간 초과 ({timeout:.1f}s)")
            self.sock.settimeout(rem)
            chunk = self.sock.recv(4096)
            if not chunk:
                raise ConnectionError("컨트롤러 연결이 종료되었습니다.")
            self._buf += chunk

    def send_command(self, cmd: str, timeout: float = 5.0) -> Tuple[str, List[str]]:
        assert self.sock is not None
        payload = (cmd.rstrip("\r\n") + "\r\n").encode("ascii")
        self.sock.sendall(payload)
        info_lines: List[str] = []
        while True:
            line = self._readline(timeout)
            if not line:
                continue
            low = line.lower()
            if low.startswith("ok") or low.startswith("error:") or low.startswith("alarm:"):
                return line, info_lines
            info_lines.append(line)

    def query_status_report(self, timeout: float = 3.0) -> str:
        assert self.sock is not None
        self.sock.sendall(b"?")
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            line = self._readline(max(0.1, deadline - time.monotonic()))
            if line.startswith("<") and line.endswith(">"):
                return line
        raise TimeoutError("실시간 상태(?) 응답 시간 초과")


def wait_for_reconnect(host: str, port: int, timeout_s: float) -> TcpGrblClient:
    print(f"==> 재연결 대기 중 ({host}:{port}, 최대 {timeout_s:.0f}s)...")
    deadline = time.monotonic() + timeout_s
    last_err: Exception | None = None
    while time.monotonic() < deadline:
        client = TcpGrblClient(host, port, timeout=3.0)
        try:
            client.connect()
            print(f"    [OK] 재연결 성공 ({host}:{port})")
            return client
        except OSError as ex:
            last_err = ex
            client.close()
            time.sleep(0.5)
    raise TimeoutError(f"재연결 실패 ({timeout_s:.0f}s 초과): {last_err}")


def print_status(client: TcpGrblClient) -> None:
    final_id, id_lines = client.send_command("$I+", timeout=5.0)
    print("[$I+]")
    for line in id_lines:
        print(f"  {line}")
    print(f"  -> {final_id}")

    final_ota, ota_lines = client.send_command("$OTA:STATUS", timeout=5.0)
    print("[$OTA:STATUS]")
    for line in ota_lines:
        print(f"  {line}")
    print(f"  -> {final_ota}")

    try:
        st = client.query_status_report(timeout=2.0)
        print(f"[?] {st}")
    except Exception as ex:
        print(f"[?] 조회 실패: {ex}")


def cmd_update(args: argparse.Namespace) -> int:
    package_dir = Path(args.package)
    manifest, app_path, fw_bytes, fw_sha = load_local_package(package_dir)
    target_ver = str(manifest["version"])
    print(f"==> 로컬 패키지 로드 완료: {app_path}")
    print(f"    version={target_ver}, size={len(fw_bytes)} B, sha256={fw_sha}")

    client = TcpGrblClient(args.host, args.port, timeout=5.0)
    try:
        client.connect()
        print("==> 업데이트 전 상태:")
        print_status(client)

        begin_cmd = f"$OTA:BEGIN {len(fw_bytes)} {fw_sha} {target_ver}"
        final, info = client.send_command(begin_cmd, timeout=5.0)
        for line in info:
            print(f"  {line}")
        if not final.startswith("ok OTA"):
            print(f"[FAIL] BEGIN 실패: {final}", file=sys.stderr)
            return 2

        parts = final.split()
        negotiated_chunk = int(parts[2]) if len(parts) >= 3 and parts[2].isdigit() else DEFAULT_CHUNK_BYTES
        chunk_size = max(32, (min(negotiated_chunk, args.chunk_size) // 32) * 32)
        total_chunks = (len(fw_bytes) + chunk_size - 1) // chunk_size
        print(f"==> 청크 전송 시작: chunk={chunk_size} B, total_chunks={total_chunks}")

        t0 = time.monotonic()
        for seq in range(total_chunks):
            offset = seq * chunk_size
            raw_chunk = fw_bytes[offset:offset + chunk_size]
            crc = crc32_hex(raw_chunk)
            b64 = base64.b64encode(raw_chunk).decode("ascii")
            data_cmd = f"$OTA:DATA {seq} {crc} {b64}"

            ok = False
            for attempt in range(1, CHUNK_RETRIES + 1):
                try:
                    resp, resp_info = client.send_command(data_cmd, timeout=CHUNK_ACK_TIMEOUT_S)
                    if resp.strip() == f"ok {seq}":
                        ok = True
                        break
                    for line in resp_info:
                        print(f"  {line}")
                    print(f"  [RETRY {attempt}/{CHUNK_RETRIES}] seq={seq} resp={resp}")
                except Exception as ex:
                    print(f"  [RETRY {attempt}/{CHUNK_RETRIES}] seq={seq} err={ex}")

            if not ok:
                print(f"[FAIL] seq={seq} 전송 실패 → $OTA:ABORT 시도", file=sys.stderr)
                try:
                    client.send_command("$OTA:ABORT", timeout=3.0)
                except Exception:
                    pass
                return 3

            if (seq + 1) % 32 == 0 or (seq + 1) == total_chunks:
                pct = (seq + 1) * 100.0 / total_chunks
                print(f"    진행률: {seq + 1}/{total_chunks} ({pct:.1f}%)")

        elapsed = time.monotonic() - t0
        print(f"    [OK] 전송 완료 ({elapsed:.2f}s)")

        final, info = client.send_command("$OTA:END", timeout=15.0)
        for line in info:
            print(f"  {line}")
        if final.strip() != "ok VERIFIED":
            print(f"[FAIL] END 검증 실패: {final}", file=sys.stderr)
            return 4
        print("==> Staging SHA-256 검증 통과 (ok VERIFIED)")

        if args.dry_run:
            print("==> --dry-run 지정: APPLY를 생략하고 ABORT 합니다.")
            client.send_command("$OTA:ABORT", timeout=3.0)
            return 0

        final, info = client.send_command("$OTA:APPLY", timeout=5.0)
        for line in info:
            print(f"  {line}")
        if "REBOOTING" not in final:
            print(f"[FAIL] APPLY 실패: {final}", file=sys.stderr)
            return 5
        print("==> 부트로더 적용 및 재부팅 시작 (ok REBOOTING)")
    finally:
        client.close()

    time.sleep(1.5)
    client = wait_for_reconnect(args.host, args.port, RECONNECT_TIMEOUT_S)
    try:
        print(f"==> 안정화 대기 ({POST_BOOT_STABILIZE_S:.1f}s)...")
        time.sleep(POST_BOOT_STABILIZE_S)
        print("==> 재부팅 후 상태:")
        print_status(client)

        if args.no_confirm:
            print("==> --no-confirm 지정: $OTA:CONFIRM을 전송하지 않습니다.")
            print("    (IWDG 8초 × 3회 초과 시 부트로더가 직전 펌웨어+NVS로 자동 롤백합니다.)")
            return 0

        final, info = client.send_command("$OTA:CONFIRM", timeout=5.0)
        for line in info:
            print(f"  {line}")
        if final.strip() != "ok CONFIRMED":
            print(f"[FAIL] CONFIRM 실패: {final}", file=sys.stderr)
            return 6

        print("==> 업데이트 확정 완료 (ok CONFIRMED)!")
        print_status(client)
        return 0
    finally:
        client.close()


def cmd_rollback(args: argparse.Namespace) -> int:
    client = TcpGrblClient(args.host, args.port, timeout=5.0)
    try:
        client.connect()
        final, info = client.send_command("$OTA:ROLLBACK", timeout=5.0)
        for line in info:
            print(f"  {line}")
        if "REBOOTING" not in final:
            print(f"[FAIL] ROLLBACK 거부/실패: {final}", file=sys.stderr)
            return 2
        print("==> 수동 롤백 요청 완료 (ok REBOOTING)")
    finally:
        client.close()

    time.sleep(1.5)
    client = wait_for_reconnect(args.host, args.port, RECONNECT_TIMEOUT_S)
    try:
        time.sleep(POST_BOOT_STABILIZE_S)
        print("==> 롤백 후 상태:")
        print_status(client)
        return 0
    finally:
        client.close()


def cmd_status(args: argparse.Namespace) -> int:
    client = TcpGrblClient(args.host, args.port, timeout=5.0)
    try:
        client.connect()
        print_status(client)
        return 0
    finally:
        client.close()


def cmd_abort(args: argparse.Namespace) -> int:
    client = TcpGrblClient(args.host, args.port, timeout=5.0)
    try:
        client.connect()
        final, info = client.send_command("$OTA:ABORT", timeout=5.0)
        for line in info:
            print(f"  {line}")
        print(f"  -> {final}")
        return 0 if final.startswith("ok") else 1
    finally:
        client.close()


def main() -> int:
    parser = argparse.ArgumentParser(description="로컬 OTA 패키지 실보드 실증 도구")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_status = sub.add_parser("status", help="$I+ 및 $OTA:STATUS 조회")
    p_status.add_argument("--host", required=True, help="보드 IP (예: 192.168.0.30)")
    p_status.add_argument("--port", type=int, default=DEFAULT_PORT)
    p_status.set_defaults(func=cmd_status)

    p_update = sub.add_parser("update", help="로컬 디렉터리의 manifest.json + bin으로 OTA 수행")
    p_update.add_argument("--host", required=True, help="보드 IP (예: 192.168.0.30)")
    p_update.add_argument("--port", type=int, default=DEFAULT_PORT)
    p_update.add_argument("--package", required=True, help="manifest.json과 firmware-app.bin이 있는 로컬 폴더")
    p_update.add_argument("--chunk-size", type=int, default=DEFAULT_CHUNK_BYTES, help="최대 청크 크기(32배수)")
    p_update.add_argument("--no-confirm", action="store_true", help="재부팅 후 $OTA:CONFIRM 생략(자동 롤백 테스트용)")
    p_update.add_argument("--dry-run", action="store_true", help="END 검증까지만 수행하고 APPLY 없이 ABORT")
    p_update.set_defaults(func=cmd_update)

    p_rb = sub.add_parser("rollback", help="$OTA:ROLLBACK 요청 및 복원 확인")
    p_rb.add_argument("--host", required=True, help="보드 IP (예: 192.168.0.30)")
    p_rb.add_argument("--port", type=int, default=DEFAULT_PORT)
    p_rb.set_defaults(func=cmd_rollback)

    p_abort = sub.add_parser("abort", help="$OTA:ABORT 전송")
    p_abort.add_argument("--host", required=True, help="보드 IP (예: 192.168.0.30)")
    p_abort.add_argument("--port", type=int, default=DEFAULT_PORT)
    p_abort.set_defaults(func=cmd_abort)

    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
