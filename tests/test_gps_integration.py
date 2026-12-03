"""Exercise the NMEA, NTRIP and MQTT paths against real Linux daemons."""
import contextlib
import json
import os
from pathlib import Path
import pty
import queue
import select
import socket
import subprocess
import sys
import tempfile
import threading
import time
import tty


def start(stack, *command, **options):
    process = subprocess.Popen(command, **options)
    stack.callback(process.wait, 5)
    stack.callback(process.terminate)
    return process


def nmea_sentence(body):
    checksum = 0
    for byte in body.encode("ascii"):
        checksum ^= byte
    return f"${body}*{checksum:02X}\r\n".encode("ascii")


def expect_sample(messages, expected):
    deadline = time.monotonic() + 8
    last_message = None
    while time.monotonic() < deadline:
        try:
            last_message = messages.get(timeout=max(0, deadline - time.monotonic()))
        except queue.Empty:
            break
        if all(last_message.get(key) == value for key, value in expected.items()):
            return
    raise AssertionError(f"Expected {expected}. Last MQTT payload was {last_message}.")


def feed_receiver(master, quality, stopped):
    for epoch in range(3600):
        if stopped.is_set():
            break
        timestamp = f"12{epoch // 60:02d}{epoch % 60:02d}.00"
        for body in (
            f"GPRMC,{timestamp},A,4500.0000,N,07500.0000,W,10.0,90.0,021226,,,A",
            f"GPGGA,{timestamp},4500.0000,N,07500.0000,W,{quality[0]},12,0.8,100.0,M,-35.0,M,,",
            "GPGSA,A,3,01,02,03,04,05,06,07,08,09,10,11,12,1.5,0.8,1.2",
        ):
            os.write(master, nmea_sentence(body))
        stopped.wait(0.25)


def serve_corrections(server, protocol, frame):
    client, _ = server.accept()
    with client, client.makefile("rb") as request:
        client.settimeout(8)
        assert request.readline() == b"GET /TEST HTTP/1.1\r\n"
        headers = {}
        while (line := request.readline()) != b"\r\n":
            name, value = line.split(b":", 1)
            headers[name.lower()] = value.strip()
        assert headers[b"authorization"] == b"Basic dTpw"
        if protocol == "icy":
            client.sendall(b"ICY 200 OK\r\n")
        else:
            client.sendall(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n")
        gga = request.readline()
        assert gga.startswith(b"$GPGGA,") and b",N,07500.0000,W," in gga
        invalid_frame = frame[:-1] + bytes([frame[-1] ^ 1])
        for part in (invalid_frame, frame[:5], frame[5:]):
            if protocol == "chunked":
                part = f"{len(part):X}\r\n".encode("ascii") + part + b"\r\n"
            client.sendall(part)
        if protocol == "chunked":
            client.sendall(b"0\r\n\r\n")


def expect_uart(master, frame):
    received = b""
    deadline = time.monotonic() + 10
    while frame not in received and time.monotonic() < deadline:
        if select.select([master], [], [], 0.2)[0]:
            received += os.read(master, 4096)
    # gpsd can still emit receiver detection probes during the first session.
    assert received[received.find(b"\xd3"):] == frame, (
        f"Expected one valid RTCM frame, received {received.hex()}"
    )


def main():
    executable = sys.argv[1]
    relay = Path(__file__).resolve().parents[1] / "deploy/telemv2-ntrip.py"
    with contextlib.ExitStack() as stack:
        work = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        work.chmod(0o755)
        control = str(work / "gpsd.sock")
        master, slave = pty.openpty()
        stack.callback(os.close, master)
        stack.callback(os.close, slave)
        tty.setraw(slave)
        device = str(work / "serial0")
        os.symlink(os.ttyname(slave), device)
        start(stack, "gpsd", "-N", "-n", "-p", "-s", "115200", "-F", control, device)
        start(stack, "mosquitto", stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(0.5)
        subscriber = start(stack, "mosquitto_sub", "-t", "uosm/car1/tlm",
                           stdout=subprocess.PIPE, text=True)
        messages = queue.Queue()

        def read_mqtt():
            for line in subscriber.stdout:
                messages.put(json.loads(line))

        threading.Thread(target=read_mqtt, daemon=True).start()
        start(stack, executable, stdout=subprocess.DEVNULL)
        quality = [1]
        stopped = threading.Event()
        receiver = threading.Thread(target=feed_receiver, args=(master, quality, stopped))
        receiver.start()
        stack.callback(receiver.join)
        stack.callback(stopped.set)
        expected = {"lat": 45, "lon": -75, "alt": 100, "gs": 18.5184}
        expect_sample(messages, dict(expected, fix=1))

        # The fake caster gates its corrections on receiving the receiver's GGA.
        frame = bytes.fromhex("d300133ed001" + "00" * 16 + "36fab9")
        with socket.create_server(("127.0.0.1", 0)) as server:
            server.settimeout(22)
            env = dict(os.environ, GPS_DEVICE=device, GPSD_SOCKET=control,
                       NTRIP_URL=f"ntrip://u:p@127.0.0.1:{server.getsockname()[1]}/TEST")
            start(stack, sys.executable, str(relay), env=env)
            for protocol, gga_quality in (("icy", 5), ("chunked", 4)):
                serve_corrections(server, protocol, frame)
                expect_uart(master, frame)
                # The receiver is simulated. Change its GGA quality only after
                # checking the actual RTCM bytes written by gpsd.
                quality[0] = gga_quality
                expect_sample(messages, dict(expected, fix=gga_quality))
                print(f"{protocol}: RTCM bytes, rover GGA and MQTT fix {gga_quality} verified")


if __name__ == "__main__":
    main()
