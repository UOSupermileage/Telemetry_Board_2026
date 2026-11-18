#!/usr/bin/env python3
"""Keep a dead caster from blocking gpsd's initial UART/client startup."""
import os
import base64
import socket
import subprocess
import time
from urllib.parse import unquote, urlsplit


def main():
    url = os.environ.get("NTRIP_URL", "")
    if not url:
        return
    try:
        caster = urlsplit(url)
        port = caster.port or 2101
    except ValueError:
        raise SystemExit("NTRIP_URL contains an invalid host or port.") from None
    if caster.scheme != "ntrip" or not caster.hostname or not caster.path.strip("/"):
        raise SystemExit("NTRIP_URL must specify an NTRIP caster and mount.")
    request = b"GET / HTTP/1.0\r\nUser-Agent: NTRIP TelemV2/1.0\r\n"
    if caster.username is not None:
        credentials = f"{unquote(caster.username)}:{unquote(caster.password or '')}"
        request += b"Authorization: Basic " + base64.b64encode(credentials.encode()) + b"\r\n"
    request += b"\r\n"
    reported = False
    while True:
        try:
            with socket.create_connection((caster.hostname, port), timeout=5) as peer:
                peer.settimeout(5)
                peer.sendall(request)
                with peer.makefile("rb") as reply:
                    response = reply.readline(256)
                if not response.startswith((b"SOURCETABLE 200", b"HTTP/1.0 200", b"HTTP/1.1 200", b"ICY 200")):
                    raise OSError("Caster not ready")
        except OSError:
            if not reported:
                print("Caster unavailable; gpsd continues serving the UART. Retrying every 15 seconds.", flush=True)
                reported = True
            time.sleep(15)
            continue
        environment = dict(os.environ)
        environment.setdefault("GPSD_SOCKET", "/run/telemv2-gpsd.sock")
        try:
            result = subprocess.run(
                ["/usr/sbin/gpsdctl", "add", url], env=environment,
                capture_output=True, timeout=10, check=False,
            )
            if result.returncode == 0:
                print("NTRIP source submitted to gpsd; check fix quality to verify RTK.", flush=True)
                return
        except (OSError, subprocess.TimeoutExpired):
            pass
        print("Could not attach NTRIP source; retrying.", flush=True)
        time.sleep(15)


if __name__ == "__main__":
    main()
