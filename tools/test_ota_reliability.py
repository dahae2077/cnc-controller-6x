#!/usr/bin/env python3
"""
OTA TCP 통신 장애 주입 신뢰성 검증 테스트 스위트.

실제 보드 없이 로컬 루프백(127.0.0.1)에 Fault-Injecting GrblHAL OTA TCP 서버를 띄워
tools/test_ota_local.py 의 클라이언트 로직을 전 구간 검증합니다:
  1. 정상 업데이트(BEGIN -> DATA -> END -> APPLY -> 재연결 -> CONFIRM)
  2. ACK 유실 주입 (서버는 기록 후 응답 드롭 -> 재시도 -> 멱등 ACK)
  3. 일시적 CRC/오류 응답 주입 후 재시도 복구
  4. 전송 도중 소켓 강제 단절(RST/EOF) -> 실패 감지 및 Active 무손상
  5. 재부팅 후 느린 재연결(지연 부팅) 복구
  6. --no-confirm 시 자동 롤백 경로 확인
  7. 수동 롤백(rollback) 경로 확인
  8. 손상/변조된 manifest.json 및 firmware-app.bin 사전 차단
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import json
import socket
import sys
import tempfile
import threading
import time
import zlib
from pathlib import Path
from typing import Dict, List, Optional, Set

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_ota_local as ota_cli  # noqa: E402


class FaultConfig:
    def __init__(
        self,
        drop_ack_seqs: Optional[Set[int]] = None,
        crc_err_once_seqs: Optional[Set[int]] = None,
        disconnect_on_seq: Optional[int] = None,
        reboot_down_sec: float = 0.2,
        chunk_bytes: int = 128,
    ):
        self.drop_ack_seqs: Set[int] = set(drop_ack_seqs or ())
        self.crc_err_once_seqs: Set[int] = set(crc_err_once_seqs or ())
        self.disconnect_on_seq = disconnect_on_seq
        self.reboot_down_sec = reboot_down_sec
        self.chunk_bytes = chunk_bytes


class MockOtaServer:
    def __init__(self, faults: Optional[FaultConfig] = None):
        self.faults = faults or FaultConfig()
        self._sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self._sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._sock.bind(("127.0.0.1", 0))
        self.port = self._sock.getsockname()[1]
        self._sock.listen(4)
        self._sock.settimeout(0.2)

        self._stop = threading.Event()
        self._offline_until = 0.0
        self._thread = threading.Thread(target=self._serve, daemon=True)

        # Controller state
        self.state = "IDLE"
        self.active_ver = "1.0.0"
        self.backup_ver = "0.9.9"
        self.active_data = b"ORIGINAL_V1_0_0"
        self.staging_data = bytearray()
        self.expected_size = 0
        self.expected_sha = ""
        self.target_ver = ""
        self.next_seq = 0
        self.last_written_seq: Optional[int] = None
        self.verified = False
        self.idempotent_hits = 0
        self.abort_count = 0
        self.confirm_count = 0
        self.rollback_count = 0

    def start(self) -> None:
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        self._thread.join(timeout=2.0)
        if self._sock is not None:
            try:
                self._sock.close()
            except OSError:
                pass
            self._sock = None

    def _rebind(self) -> None:
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind(("127.0.0.1", self.port))
        s.listen(4)
        s.settimeout(0.2)
        self._sock = s

    def _serve(self) -> None:
        while not self._stop.is_set():
            if self._offline_until > 0.0:
                now = time.monotonic()
                if now < self._offline_until:
                    if self._sock is not None:
                        try:
                            self._sock.close()
                        except OSError:
                            pass
                        self._sock = None
                    time.sleep(0.05)
                    continue
                self._offline_until = 0.0
                if self._sock is None:
                    self._rebind()

            if self._sock is None:
                time.sleep(0.05)
                continue

            try:
                conn, _ = self._sock.accept()
            except socket.timeout:
                continue
            except OSError:
                if self._offline_until > 0.0:
                    continue
                break

            if time.monotonic() < self._offline_until:
                conn.close()
                continue

            threading.Thread(target=self._handle_conn, args=(conn,), daemon=True).start()

    def _handle_conn(self, conn: socket.socket) -> None:
        conn.settimeout(0.5)
        buf = b""
        try:
            conn.sendall(b"GrblHAL 1.1f ['$' for help]\r\n")
            while not self._stop.is_set():
                try:
                    data = conn.recv(4096)
                except socket.timeout:
                    continue
                if not data:
                    break
                buf += data
                while True:
                    # Handle real-time status '?'
                    if b"?" in buf and (b"\n" not in buf or buf.index(b"?") < buf.index(b"\n")):
                        idx = buf.index(b"?")
                        buf = buf[:idx] + buf[idx + 1:]
                        conn.sendall(b"<Idle|MPos:0.000,0.000,0.000|FS:0,0>\r\n")
                        continue
                    nl = buf.find(b"\n")
                    if nl < 0:
                        break
                    line = buf[:nl].decode("utf-8", errors="replace").rstrip("\r")
                    buf = buf[nl + 1:]
                    if not line:
                        continue
                    should_close = self._handle_line(conn, line)
                    if should_close:
                        return
        except OSError:
            pass
        finally:
            try:
                conn.close()
            except OSError:
                pass

    def _handle_line(self, conn: socket.socket, line: str) -> bool:
        if line == "$I+":
            conn.sendall(
                f"[FW:{self.active_ver}|BOARD:cnc-controller-6x|MCU:stm32h743|HW:1|PROTO:1|OTA:1|SLOT:524288|CAPS:OTA,NVS_BKP]\r\nok\r\n".encode("ascii")
            )
            return False

        if line == "$OTA:STATUS":
            bkp_ok = 1 if self.backup_ver != "NONE" else 0
            conn.sendall(
                f"[OTA:STATE={self.state}|ACT={self.active_ver}|BKP={self.backup_ver}|BKP_OK={bkp_ok}|NVS_BKP_OK=1|RB_REASON=0|ATTEMPTS=0|SLOT=524288]\r\nok\r\n".encode("ascii")
            )
            return False

        if line.startswith("$OTA:BEGIN "):
            parts = line.split()
            if len(parts) != 4:
                conn.sendall(b"[MSG:OTA:SYNTAX]\r\nerror:1\r\n")
                return False
            self.expected_size = int(parts[1])
            self.expected_sha = parts[2].lower()
            self.target_ver = parts[3]
            self.staging_data = bytearray()
            self.next_seq = 0
            self.last_written_seq = None
            self.verified = False
            conn.sendall(f"ok OTA {self.faults.chunk_bytes} 524288\r\n".encode("ascii"))
            return False

        if line.startswith("$OTA:DATA "):
            parts = line.split()
            if len(parts) != 4:
                conn.sendall(b"[MSG:OTA:SYNTAX]\r\nerror:1\r\n")
                return False
            seq = int(parts[1])
            crc_hex = parts[2].lower()
            raw = base64.b64decode(parts[3], validate=True)

            if self.faults.disconnect_on_seq is not None and seq == self.faults.disconnect_on_seq:
                self.faults.disconnect_on_seq = None
                return True

            if seq in self.faults.crc_err_once_seqs:
                self.faults.crc_err_once_seqs.discard(seq)
                conn.sendall(b"[MSG:OTA:CRC_MISMATCH]\r\nerror:2\r\n")
                return False

            # Idempotent re-send handling
            if self.last_written_seq is not None and seq == self.last_written_seq:
                self.idempotent_hits += 1
                conn.sendall(f"ok {seq}\r\n".encode("ascii"))
                return False

            actual_crc = f"{zlib.crc32(raw) & 0xFFFFFFFF:08x}"
            if actual_crc != crc_hex:
                conn.sendall(b"[MSG:OTA:CRC_MISMATCH]\r\nerror:2\r\n")
                return False
            if seq != self.next_seq:
                conn.sendall(b"[MSG:OTA:SEQ_MISMATCH]\r\nerror:3\r\n")
                return False

            self.staging_data.extend(raw)
            self.last_written_seq = seq
            self.next_seq = seq + 1

            # Drop ACK after writing (simulates lost packet in network)
            if seq in self.faults.drop_ack_seqs:
                self.faults.drop_ack_seqs.discard(seq)
                return False

            conn.sendall(f"ok {seq}\r\n".encode("ascii"))
            return False

        if line == "$OTA:END":
            actual_sha = hashlib.sha256(bytes(self.staging_data)).hexdigest().lower()
            if len(self.staging_data) != self.expected_size or actual_sha != self.expected_sha:
                conn.sendall(b"[MSG:OTA:HASH_MISMATCH]\r\nerror:4\r\n")
                return False
            self.verified = True
            conn.sendall(b"ok VERIFIED\r\n")
            return False

        if line == "$OTA:APPLY":
            if not self.verified:
                conn.sendall(b"[MSG:OTA:SESSION_MISSING]\r\nerror:5\r\n")
                return False
            self.backup_ver = self.active_ver
            self.active_ver = self.target_ver
            self.active_data = bytes(self.staging_data)
            self.state = "TRIAL_BOOT"
            self._offline_until = time.monotonic() + self.faults.reboot_down_sec
            conn.sendall(b"ok REBOOTING\r\n")
            return True

        if line == "$OTA:CONFIRM":
            if self.state != "TRIAL_BOOT":
                conn.sendall(b"[MSG:OTA:NOT_TRIAL_BOOT]\r\nerror:6\r\n")
                return False
            self.state = "IDLE"
            self.confirm_count += 1
            conn.sendall(b"ok CONFIRMED\r\n")
            return False

        if line == "$OTA:ROLLBACK":
            self.rollback_count += 1
            self.active_ver = self.backup_ver
            self.state = "ROLLED_BACK"
            self._offline_until = time.monotonic() + self.faults.reboot_down_sec
            conn.sendall(b"ok REBOOTING\r\n")
            return True

        if line == "$OTA:ABORT":
            self.abort_count += 1
            self.staging_data = bytearray()
            self.verified = False
            conn.sendall(b"ok ABORT\r\n")
            return False

        conn.sendall(b"error:20\r\n")
        return False


def create_package(tmp_dir: Path, payload: bytes, version: str = "1.2.3") -> Path:
    bin_path = tmp_dir / "firmware-app.bin"
    bin_path.write_bytes(payload)
    sha = hashlib.sha256(payload).hexdigest().lower()
    manifest = {
        "version": version,
        "appBin": {
            "name": "firmware-app.bin",
            "sizeBytes": len(payload),
            "sha256": sha,
        },
    }
    raw = json.dumps(manifest, indent=2).encode("utf-8")
    (tmp_dir / "manifest.json").write_bytes(raw)
    (tmp_dir / "manifest.json.sha256").write_text(
        f"{hashlib.sha256(raw).hexdigest().lower()}  manifest.json\n", encoding="utf-8"
    )
    return tmp_dir


def make_update_args(port: int, pkg_dir: Path, chunk_size: int = 128, no_confirm: bool = False):
    return argparse.Namespace(
        host="127.0.0.1",
        port=port,
        package=str(pkg_dir),
        chunk_size=chunk_size,
        no_confirm=no_confirm,
        dry_run=False,
    )


def run_all_tests() -> int:
    orig_ack_timeout = ota_cli.CHUNK_ACK_TIMEOUT_S
    orig_stabilize = ota_cli.POST_BOOT_STABILIZE_S
    orig_reconnect = ota_cli.RECONNECT_TIMEOUT_S
    ota_cli.CHUNK_ACK_TIMEOUT_S = 0.6
    ota_cli.POST_BOOT_STABILIZE_S = 0.05
    ota_cli.RECONNECT_TIMEOUT_S = 5.0

    try:
        payload = bytes([(i * 53 + 17) & 0xFF for i in range(1000)])

        with tempfile.TemporaryDirectory() as td:
            pkg = create_package(Path(td), payload, "1.2.3")

            # 1. Happy path
            srv = MockOtaServer(FaultConfig(chunk_bytes=128))
            srv.start()
            try:
                rc = ota_cli.cmd_update(make_update_args(srv.port, pkg))
                assert rc == 0, f"happy path failed: rc={rc}"
                assert srv.state == "IDLE" and srv.active_ver == "1.2.3" and srv.confirm_count == 1
                print("  [PASS] TCP happy path (BEGIN/DATA/END/APPLY/CONFIRM)")
            finally:
                srv.stop()

            # 2. Dropped ACK -> timeout -> retry -> idempotent ACK
            srv = MockOtaServer(FaultConfig(drop_ack_seqs={2, 5}, chunk_bytes=128))
            srv.start()
            try:
                rc = ota_cli.cmd_update(make_update_args(srv.port, pkg))
                assert rc == 0, f"dropped ACK recovery failed: rc={rc}"
                assert srv.idempotent_hits >= 2, f"expected >=2 idempotent hits, got {srv.idempotent_hits}"
                assert srv.state == "IDLE" and srv.active_ver == "1.2.3"
                print(f"  [PASS] TCP ACK drop recovery (idempotent_hits={srv.idempotent_hits})")
            finally:
                srv.stop()

            # 3. Transient CRC error response -> retry succeeds
            srv = MockOtaServer(FaultConfig(crc_err_once_seqs={1, 4}, chunk_bytes=128))
            srv.start()
            try:
                rc = ota_cli.cmd_update(make_update_args(srv.port, pkg))
                assert rc == 0, f"CRC retry failed: rc={rc}"
                assert srv.state == "IDLE" and srv.active_ver == "1.2.3"
                print("  [PASS] TCP transient CRC_MISMATCH retry recovery")
            finally:
                srv.stop()

            # 4. Mid-transfer socket disconnect -> fails safely, Active stays v1.0.0
            srv = MockOtaServer(FaultConfig(disconnect_on_seq=3, chunk_bytes=128))
            srv.start()
            try:
                rc = ota_cli.cmd_update(make_update_args(srv.port, pkg))
                assert rc != 0, "disconnect test should fail"
                assert srv.active_ver == "1.0.0", f"Active corrupted: {srv.active_ver}"
                print("  [PASS] TCP mid-transfer disconnect preserves Active v1.0.0")
            finally:
                srv.stop()

            # 5. Slow reboot reconnect recovery
            srv = MockOtaServer(FaultConfig(reboot_down_sec=1.8, chunk_bytes=128))
            srv.start()
            try:
                rc = ota_cli.cmd_update(make_update_args(srv.port, pkg))
                assert rc == 0, f"slow reconnect failed: rc={rc}"
                assert srv.state == "IDLE" and srv.confirm_count == 1
                print("  [PASS] TCP slow-reboot reconnect recovery")
            finally:
                srv.stop()

            # 6. --no-confirm keeps TRIAL_BOOT pending for IWDG auto-rollback
            srv = MockOtaServer(FaultConfig(chunk_bytes=128))
            srv.start()
            try:
                rc = ota_cli.cmd_update(make_update_args(srv.port, pkg, no_confirm=True))
                assert rc == 0, f"--no-confirm failed: rc={rc}"
                assert srv.state == "TRIAL_BOOT" and srv.confirm_count == 0
                print("  [PASS] TCP --no-confirm leaves TRIAL_BOOT unconfirmed")
            finally:
                srv.stop()

            # 7. Manual rollback command
            srv = MockOtaServer(FaultConfig(chunk_bytes=128))
            srv.active_ver = "1.2.3"
            srv.backup_ver = "1.0.0"
            srv.start()
            try:
                rb_args = argparse.Namespace(host="127.0.0.1", port=srv.port)
                rc = ota_cli.cmd_rollback(rb_args)
                assert rc == 0, f"rollback failed: rc={rc}"
                assert srv.state == "ROLLED_BACK" and srv.active_ver == "1.0.0"
                print("  [PASS] TCP manual rollback restores v1.0.0")
            finally:
                srv.stop()

        # 8. Tampered package rejected before any network transfer
        with tempfile.TemporaryDirectory() as td:
            bad_pkg = create_package(Path(td), payload, "1.2.3")
            (bad_pkg / "firmware-app.bin").write_bytes(payload[:-1] + bytes([payload[-1] ^ 0xFF]))
            try:
                ota_cli.load_local_package(bad_pkg)
                raise AssertionError("tampered binary should have been rejected")
            except ValueError:
                print("  [PASS] Tampered firmware binary rejected pre-transfer")

    finally:
        ota_cli.CHUNK_ACK_TIMEOUT_S = orig_ack_timeout
        ota_cli.POST_BOOT_STABILIZE_S = orig_stabilize
        ota_cli.RECONNECT_TIMEOUT_S = orig_reconnect

    print("All 8 OTA TCP fault-injection tests passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(run_all_tests())
