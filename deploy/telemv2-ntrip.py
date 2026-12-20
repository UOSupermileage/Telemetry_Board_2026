#!/usr/bin/env python3
"""Relay NTRIP corrections through gpsd's local device-control socket."""
import base64
import http.client
import os
import select
import socket
import threading
import time
from urllib.parse import unquote, urlsplit


def write_corrections(control_socket, device, data):
    # gpsd expects each control command on a separate connection.
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as control:
        control.settimeout(2)
        control.connect(control_socket)
        control.sendall(b"&" + device + b"=" + data.hex().encode("ascii") + b"\n")
        control.shutdown(socket.SHUT_WR)
        with control.makefile("rb") as reply:
            answer = reply.readline(128)
            # Older gpsd answers "OK"; gpsd 3.25+ answers {"class":"ACK"}.
            if not (answer.startswith(b"OK") or b"\"ACK\"" in answer):
                raise OSError(f"gpsd rejected an RTCM write: {answer!r}")


def send_gga(gps, caster, stopped):
    """Forward a fresh receiver GGA at most once every five seconds."""
    pending = b""
    next_send = 0
    try:
        while not stopped.is_set():
            if not select.select([gps], [], [], 1)[0]:
                continue
            data = gps.recv(4096)
            if not data:
                raise OSError("gpsd closed the NMEA stream")
            lines = (pending + data).split(b"\n")
            pending = lines.pop()[-4096:]
            for line in lines:
                fields = line.split(b",")
                if (line.startswith(b"$") and line[3:6] == b"GGA"
                        and len(fields) > 6 and fields[6] in (b"1", b"2", b"4", b"5")):
                    now = time.monotonic()
                    if now >= next_send:
                        caster.sendall(line.rstrip(b"\r") + b"\r\n")
                        next_send = now + 5
    except OSError:
        if not stopped.is_set():
            try:
                caster.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass


def crc24q(data):
    crc = 0
    for byte in data:
        crc ^= byte << 16
        for _ in range(8):
            crc <<= 1
            if crc & 0x1000000:
                crc ^= 0x1864CFB
    return crc


def relay(reader, control_socket, device):
    started = False
    # Scan for the preamble, including past optional ICY response headers.
    while preamble := reader.read(1):
        if preamble != b"\xd3":
            continue
        length = reader.read(2)
        if len(length) < 2:
            break
        if length[0] & 0xFC:
            continue
        payload_size = int.from_bytes(length, "big")
        body = reader.read(payload_size + 3)
        if len(body) != payload_size + 3:
            break
        frame = preamble + length + body
        if crc24q(frame[:-3]) != int.from_bytes(frame[-3:], "big"):
            continue
        write_corrections(control_socket, device, frame)
        if not started:
            print("RTCM forwarding to gpsd started.", flush=True)
            started = True
    raise OSError("caster closed the correction stream")


def run_session(host, port, request, control_socket, device):
    with socket.create_connection((host, port), timeout=10) as caster:
        caster.settimeout(15)
        caster.sendall(request)
        if caster.recv(1, socket.MSG_PEEK) == b"I":
            with caster.makefile("rb") as reader:
                if reader.readline(256).strip() != b"ICY 200 OK":
                    raise OSError("caster rejected the mount")
                run_relay(caster, reader, control_socket, device)
        else:
            # HTTPResponse decodes HTTP/1.1 chunked transfer framing.
            with http.client.HTTPResponse(caster) as reader:
                reader.begin()
                if reader.status != 200 or reader.getheader("Content-Type", "").lower().startswith(
                    "gnss/sourcetable"
                ):
                    raise OSError("caster rejected the mount")
                run_relay(caster, reader, control_socket, device)


def run_relay(caster, reader, control_socket, device):
    with socket.create_connection(("127.0.0.1", 2947), timeout=2) as gps:
        gps.sendall(b'?WATCH={"enable":true,"json":false,"nmea":true};\n')
        stopped = threading.Event()
        gga = threading.Thread(target=send_gga, args=(gps, caster, stopped))
        gga.start()
        try:
            relay(reader, control_socket, device)
        finally:
            stopped.set()
            try:
                caster.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
            gga.join()


def main():
    url = os.environ.get("NTRIP_URL", "")
    if not url:
        return
    try:
        caster = urlsplit(url)
        host = caster.hostname
        port = caster.port or 2101
    except ValueError:
        raise SystemExit("NTRIP_URL contains an invalid host or port.") from None
    if caster.scheme != "ntrip" or not host or not caster.path.strip("/"):
        raise SystemExit("NTRIP_URL must specify an NTRIP caster and mount.")
    authority = f"[{host}]:{port}" if ":" in host else f"{host}:{port}"
    target = caster.path + (f"?{caster.query}" if caster.query else "")
    if any(not part.isascii() or any(ord(char) <= 32 for char in part)
           for part in (authority, target)):
        raise SystemExit("Percent-encode spaces and non-ASCII characters in NTRIP_URL.")
    device = os.fsencode(os.environ.get("GPS_DEVICE", ""))
    if not device or any(char in device for char in b"= \t\r\n"):
        raise SystemExit("GPS_DEVICE is incompatible with the gpsd control socket.")
    control_socket = os.environ.get("GPSD_SOCKET", "/run/telemv2-gpsd.sock")
    request = (
        f"GET {target} HTTP/1.1\r\nHost: {authority}\r\n"
        "Ntrip-Version: Ntrip/2.0\r\nUser-Agent: NTRIP TelemV2/1.0\r\n"
        "Accept: */*\r\nConnection: close\r\n"
    ).encode("ascii")
    if caster.username is not None:
        credentials = f"{unquote(caster.username)}:{unquote(caster.password or '')}"
        request += b"Authorization: Basic " + base64.b64encode(credentials.encode()) + b"\r\n"
    request += b"\r\n"
    while True:
        try:
            run_session(host, port, request, control_socket, device)
        except (OSError, http.client.HTTPException) as error:
            print(f"RTCM relay interrupted ({error!r}). Retrying in 15 seconds.", flush=True)
            time.sleep(15)


if __name__ == "__main__":
    main()
