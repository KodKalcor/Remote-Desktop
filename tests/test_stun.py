"""Exercise the actual UDP responder on an ephemeral loopback port."""
import binascii
import os
import socket
import struct
import subprocess
import sys
import time

def crc(data):
    return struct.pack("!I", binascii.crc32(data) ^ 0x5354554E)

def test():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as picker:
        picker.bind(("127.0.0.1", 0))
        endpoint = picker.getsockname()
    child = subprocess.Popen([sys.argv[1], endpoint[0], str(endpoint[1])],
                             creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as client:
            client.bind(("127.0.0.1", 0))
            client.settimeout(0.2)
            nonce = os.urandom(12)
            head = struct.pack("!HHI", 1, 20, 0x2112A442) + nonce
            plain = head + struct.pack("!HH8s", 0x8022, 8, b"rd_tests")
            req = plain + struct.pack("!HH", 0x8028, 4) + crc(plain)
            for _ in range(10):
                assert child.poll() is None
                client.sendto(req, endpoint)
                try:
                    data, src = client.recvfrom(600)
                    break
                except (socket.timeout, ConnectionResetError):
                    time.sleep(0.05)
            else:
                raise TimeoutError("No binding response")
            assert src == endpoint
            assert len(data) == 40 and data[:20] == b"\x01\x01" + head[2:]
            assert struct.unpack_from("!HHHHI", data, 20) == (
                32, 8, 1, client.getsockname()[1] ^ 0x2112, 0x7F000001 ^ 0x2112A442)
            assert data[36:] == crc(data[:32])
            for bad in (req[:-1], head, req[:2] + b"\0\0" + req[4:],
                        b"\x00\x03" + req[2:], req[:36] + bytes(4)):
                client.sendto(bad, endpoint)
            try:
                client.recvfrom(600)
                raise AssertionError("Unexpected response to invalid request")
            except socket.timeout:
                pass
            print("Local STUN binding, source port, fingerprint and rejection checks passed.")
    finally:
        child.terminate()
        child.wait(timeout=4)

if __name__ == "__main__":
    test()
