"""A tiny RTSP camera for tests, using only the Python standard library.

It listens on this computer only, asks for a user name and password (Basic), and sends a 128x64 H.264 picture
(white left half, black right half) ten times a second over RTP inside the RTSP connection. The picture is encoded
as uncompressed ("I_PCM") macroblocks, so no video encoder is needed.

    python tools/rtsp_test_server.py [port]      # rtsp://127.0.0.1:8554/test  user "tumon", password "test pass@1"
"""

import base64
import socket
import struct
import sys
import threading
import time

USER, PASSWORD = "tumon", "test pass@1"
WIDTH, HEIGHT = 128, 64


class Bits:
    def __init__(self):
        self.out = bytearray()
        self.value = 0
        self.count = 0

    def put(self, value, bits):
        for i in range(bits - 1, -1, -1):
            self.value = (self.value << 1) | ((value >> i) & 1)
            self.count += 1
            if self.count == 8:
                self.out.append(self.value)
                self.value = self.count = 0

    def ue(self, value):
        code = value + 1
        length = code.bit_length()
        self.put(0, length - 1)
        self.put(code, length)

    def align(self):
        while self.count:
            self.put(0, 1)

    def finish(self):
        self.put(1, 1)
        self.align()
        return bytes(self.out)


def nal(header, rbsp):
    """Adds the NAL header and the bytes that stop the payload from looking like a start code."""
    out = bytearray([header])
    zeros = 0
    for byte in rbsp:
        if zeros >= 2 and byte <= 3:
            out.append(3)
            zeros = 0
        out.append(byte)
        zeros = zeros + 1 if byte == 0 else 0
    return bytes(out)


def sps():
    b = Bits()
    b.put(66, 8)      # baseline profile
    b.put(0, 8)
    b.put(30, 8)      # level 3.0
    b.ue(0)           # sps id
    b.ue(0)           # log2_max_frame_num_minus4
    b.ue(2)           # picture order count type 2
    b.ue(1)           # reference frames
    b.put(0, 1)       # no gaps
    b.ue(WIDTH // 16 - 1)
    b.ue(HEIGHT // 16 - 1)
    b.put(1, 1)       # frames only
    b.put(1, 1)       # direct 8x8
    b.put(0, 1)       # no cropping
    b.put(0, 1)       # no VUI
    return nal(0x67, b.finish())


def pps():
    b = Bits()
    b.ue(0)           # pps id
    b.ue(0)           # sps id
    b.put(0, 1)       # CAVLC
    b.put(0, 1)
    b.ue(0)           # one slice group
    b.ue(0)
    b.ue(0)
    b.put(0, 1)
    b.put(0, 2)
    b.ue(0)           # pic_init_qp_minus26 = 0 (se(0) equals ue(0))
    b.ue(0)
    b.ue(0)
    b.put(1, 1)       # deblocking control present
    b.put(0, 1)
    b.put(0, 1)
    return nal(0x68, b.finish())


def idr(number):
    b = Bits()
    b.ue(0)           # first macroblock
    b.ue(7)           # I slice
    b.ue(0)           # pps id
    b.put(0, 4)       # frame_num
    b.ue(number % 2)  # idr_pic_id
    b.put(0, 1)
    b.put(0, 1)
    b.ue(0)           # slice_qp_delta 0
    b.ue(1)           # no deblocking
    for _row in range(HEIGHT // 16):
        for column in range(WIDTH // 16):
            b.ue(25)  # I_PCM
            b.align()
            luma = 235 if column < WIDTH // 32 else 16
            for _ in range(256):
                b.put(luma, 8)
            for _ in range(128):
                b.put(128, 8)
    return nal(0x65, b.finish())


SPS, PPS = sps(), pps()


def rtp_packets(unit, sequence, timestamp, last):
    """One NAL unit as RTP payloads (whole, or split into FU-A fragments)."""
    limit = 1400
    if len(unit) <= limit:
        chunks = [(unit, last)]
    else:
        indicator = (unit[0] & 0xE0) | 28
        kind = unit[0] & 0x1F
        body = unit[1:]
        chunks = []
        for start in range(0, len(body), limit):
            piece = body[start:start + limit]
            flags = (0x80 if start == 0 else 0) | (0x40 if start + limit >= len(body) else 0)
            chunks.append((bytes([indicator, flags | kind]) + piece, last and bool(flags & 0x40)))
    for payload, marker in chunks:
        header = struct.pack("!BBHII", 0x80, (0x80 if marker else 0) | 96, sequence & 0xFFFF, timestamp, 0x54554D4F)
        sequence += 1
        packet = header + payload
        yield b"$" + struct.pack("!BH", 0, len(packet)) + packet


def stream(connection, stop):
    sequence = number = 0
    try:
        while not stop.is_set():
            timestamp = number * 9000
            data = bytearray()
            for unit, last in ((SPS, False), (PPS, False), (idr(number), True)):
                for packet in rtp_packets(unit, sequence, timestamp, last):
                    data += packet
                    sequence += 1
            connection.sendall(data)
            number += 1
            time.sleep(0.1)
    except OSError:
        pass


def serve(connection):
    stop = threading.Event()
    buffer = b""
    expected = "Basic " + base64.b64encode(f"{USER}:{PASSWORD}".encode()).decode()
    try:
        while True:
            data = connection.recv(4096)
            if not data:
                break
            buffer += data
            while True:
                if buffer.startswith(b"$"):  # RTCP from the client: skip it
                    if len(buffer) < 4:
                        break
                    size = struct.unpack("!H", buffer[2:4])[0]
                    if len(buffer) < 4 + size:
                        break
                    buffer = buffer[4 + size:]
                    continue
                end = buffer.find(b"\r\n\r\n")
                if end < 0:
                    break
                lines = buffer[:end].decode(errors="replace").split("\r\n")
                buffer = buffer[end + 4:]
                method, url = lines[0].split(" ")[:2]
                headers = {k.strip().lower(): v.strip() for k, v in (line.split(":", 1) for line in lines[1:] if ":" in line)}
                cseq = headers.get("cseq", "0")

                def reply(status="200 OK", extra="", body=""):
                    text = f"RTSP/1.0 {status}\r\nCSeq: {cseq}\r\n{extra}"
                    if body:
                        text += f"Content-Length: {len(body)}\r\n"
                    connection.sendall((text + "\r\n" + body).encode())

                if method != "OPTIONS" and headers.get("authorization") != expected:
                    reply("401 Unauthorized", 'WWW-Authenticate: Basic realm="tumon-test"\r\n')
                elif method == "OPTIONS":
                    reply(extra="Public: OPTIONS, DESCRIBE, SETUP, PLAY, TEARDOWN, GET_PARAMETER\r\n")
                elif method == "DESCRIBE":
                    sets = base64.b64encode(SPS).decode() + "," + base64.b64encode(PPS).decode()
                    sdp = ("v=0\r\no=- 0 0 IN IP4 127.0.0.1\r\ns=Tumon test\r\nc=IN IP4 0.0.0.0\r\nt=0 0\r\n"
                           "m=video 0 RTP/AVP 96\r\na=rtpmap:96 H264/90000\r\n"
                           f"a=fmtp:96 packetization-mode=1;sprop-parameter-sets={sets}\r\na=control:track1\r\n")
                    reply(extra=f"Content-Base: {url}/\r\nContent-Type: application/sdp\r\n", body=sdp)
                elif method == "SETUP":
                    reply(extra="Transport: RTP/AVP/TCP;unicast;interleaved=0-1\r\nSession: 12345678\r\n")
                elif method == "PLAY":
                    reply(extra="Session: 12345678\r\n")
                    threading.Thread(target=stream, args=(connection, stop), daemon=True).start()
                elif method == "TEARDOWN":
                    reply(extra="Session: 12345678\r\n")
                    return
                else:
                    reply(extra="Session: 12345678\r\n")
    except (OSError, ValueError):
        pass
    finally:
        stop.set()
        connection.close()


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8554
    with socket.socket() as server:
        server.bind(("127.0.0.1", port))  # this computer only
        server.listen()
        print(f"test camera at rtsp://127.0.0.1:{port}/test", flush=True)
        while True:
            connection, _ = server.accept()
            threading.Thread(target=serve, args=(connection,), daemon=True).start()


if __name__ == "__main__":
    main()
