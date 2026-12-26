#!/usr/bin/env python3
"""Scan the local network for grblHAL W5500/Ethernet controllers via UDP broadcast."""

import argparse
import json
import socket
import time

DEFAULT_PORT = 50000
DISCOVERY_MAGIC = b"GRBLHAL?"


def get_local_ipv4_addresses() -> list[str]:
    ips = set()
    try:
        hostname = socket.gethostname()
        for info in socket.getaddrinfo(hostname, None, socket.AF_INET):
            ip = info[4][0]
            if not ip.startswith("127."):
                ips.add(ip)
    except OSError:
        pass
    return sorted(ips)


def send_probe(sock: socket.socket, port: int) -> None:
    targets = {"255.255.255.255"}
    for ip in get_local_ipv4_addresses():
        parts = ip.split(".")
        if len(parts) == 4:
            targets.add(f"{parts[0]}.{parts[1]}.{parts[2]}.255")

    for target in targets:
        try:
            sock.sendto(DISCOVERY_MAGIC, (target, port))
        except OSError:
            pass


def scan(port: int = DEFAULT_PORT, timeout: float = 2.0, retries: int = 2) -> list[dict]:
    found: dict[str, dict] = {}
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        sock.bind(("0.0.0.0", 0))
        sock.settimeout(0.25)

        end_time = time.monotonic() + timeout
        next_send = 0.0
        sent = 0
        interval = max(0.3, timeout / max(retries, 1))

        while time.monotonic() < end_time:
            now = time.monotonic()
            if sent < retries and now >= next_send:
                send_probe(sock, port)
                sent += 1
                next_send = now + interval

            try:
                data, addr = sock.recvfrom(1024)
            except socket.timeout:
                continue
            except OSError:
                continue

            try:
                payload = json.loads(data.decode("utf-8", errors="ignore").strip())
            except json.JSONDecodeError:
                continue

            if not isinstance(payload, dict) or payload.get("type") != "grblHAL":
                continue

            payload.setdefault("ip", addr[0])
            payload["from"] = addr[0]
            key = payload.get("mac") or payload.get("ip")
            found[key] = payload
    finally:
        sock.close()

    return sorted(found.values(), key=lambda d: d.get("ip", ""))


def format_services(dev: dict) -> str:
    items = []
    for name, key in (("telnet", "telnet"), ("http", "http"), ("ws", "ws"), ("ftp", "ftp")):
        p = dev.get(key)
        if p:
            items.append(f"{name}:{p}")
    return ", ".join(items) if items else "-"


def main() -> int:
    parser = argparse.ArgumentParser(description="Scan LAN for grblHAL controllers")
    parser.add_argument("-p", "--port", type=int, default=DEFAULT_PORT, help=f"UDP discovery port (default: {DEFAULT_PORT})")
    parser.add_argument("-t", "--timeout", type=float, default=2.0, help="Scan timeout in seconds (default: 2.0)")
    parser.add_argument("-r", "--retries", type=int, default=2, help="Broadcast retry count (default: 2)")
    parser.add_argument("--json", action="store_true", help="Output raw JSON")
    args = parser.parse_args()

    devices = scan(port=args.port, timeout=args.timeout, retries=args.retries)

    if args.json:
        print(json.dumps(devices, indent=2))
        return 0

    if not devices:
        print(f"No grblHAL controllers found (UDP port {args.port}).")
        return 1

    print(f"{'IP':<16} {'MAC':<18} {'HOST':<16} {'MODE':<7} SERVICES")
    print("-" * 76)
    for dev in devices:
        mode = "DHCP" if dev.get("dhcp") else "Static"
        print(f"{dev.get('ip', '-'):<16} {dev.get('mac', '-'):<18} {dev.get('host', '-'):<16} {mode:<7} {format_services(dev)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
