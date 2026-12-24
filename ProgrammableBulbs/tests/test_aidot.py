"""Compile with synthetic AiDot headers and exercise both drivers without network access."""
import asyncio
from contextlib import redirect_stdout
from datetime import datetime, timezone
from io import StringIO
import ctypes as c
import ctypes.util
from functools import lru_cache
import json
import logging
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
from unittest.mock import AsyncMock, patch

from aidot.aes_utils import aes_encrypt, aes_decrypt_to_json
from aidot.discover import BroadcastProtocol
from aidot.models.device_client_model import DeviceActionRequest, LoginRequest, LoginPayload, PingRequest
from aidot.models.discover_model import DiscoverRequest
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "tools"))
import setup_aidot as setup

logging.disable(logging.CRITICAL)
EPOCH_MS = 1780000000123
USER = "test-owner"
KEY = b"test-device-key".ljust(16, b"\0")
DISCOVERY = BroadcastProtocol(None, USER).aes_key
PASSWORD = 'test-"password'
BLOCK = c.CFUNCTYPE(c.c_int, c.c_void_p, c.c_int, c.c_int, c.c_void_p, c.c_void_p)


@lru_cache(None)
def cipher(key):
    return Cipher(algorithms.AES(key), modes.ECB())


@BLOCK
def transform(key, size, encrypt, src, dst):
    algo = cipher(c.string_at(key, size))
    op = algo.encryptor() if encrypt else algo.decryptor()
    c.memmove(dst, op.update(c.string_at(src, 16)) + op.finalize(), 16)
    return 0


def build(path):
    # Isolate the driver so the optional include can never see a real key.
    for source in ("AiDot.cpp", "AiDot.h", "AiDotProtocol.h", "AiDotSocket.h", "Player.h", "Room.h"):
        shutil.copyfile(HERE.parent/source, path.parent/source)
    inc = Path.home()/".arduino15/packages/esp32/tools/esp32-libs/4.0.0/include/espressif__cjson/cJSON"
    lib = c.util.find_library("cjson") or "libcjson.so.1"
    subprocess.run([os.getenv("CXX", "c++"), "-std=c++17", "-Wall", "-Wextra", "-Werror",
                    "-shared", "-fPIC", "-I", HERE/"fakes", "-I", inc, "-I/usr/include/cjson",
                    "tests/aidot.cpp", "AiDotProtocol.cpp", path.parent/"AiDot.cpp", "Room.cpp", "Project.cpp",
                    "Lamps.cpp", "-l:"+lib, "-o", path], cwd=HERE.parent, check=True)
    driver = c.CDLL(str(path))
    driver.label.restype = c.c_char_p
    return driver


def device(i):
    return {"id": f"bulb-{i}", "password": PASSWORD, "name": f"Desk {i}", "type": "light",
            "aesKey": ["test-device-key"], "simpleVersion": 1 if i != 2 else None,
            "properties": {"ipAddress": f"192.168.1.{i}"} if i != 1 else {},
            "modelId": "lk.WIFI-RGBWLight-D0006" if i == 2 else "test"}


async def setup_test():
    client = AsyncMock()
    client.async_post_login.return_value = {"id": USER, "password": "ACCOUNT-SECRET", "accessToken": "TOKEN"}
    client.async_get_houses.return_value = [{"id": 1}, {"id": 2, "isOwner": False}]
    devices = [device(i) for i in range(1, 5)]
    devices[0]["name"] = 'Desk 🎈 "??/ \\ )tag"'
    client.async_get_devices.return_value = devices
    user, lamps = await setup.inventory(client)
    client.async_get_devices.assert_awaited_once_with(1)
    assert user == USER and len(lamps) == 4
    assert setup.select(lamps, "2,1") == [lamps[1], lamps[0]]
    return user, lamps


def generate(header):
    user, lamps = asyncio.run(setup_test())
    output = StringIO()
    with (patch.object(setup, "HEADER", header),
          patch.object(setup, "fetch", new=AsyncMock(return_value=(user, lamps))),
          patch.object(sys, "argv", ["setup_aidot.py"]),
          patch("builtins.input", side_effect=["owner@example.com", "1 2 3 4"]),
          patch("getpass.getpass", return_value="ACCOUNT-SECRET"),
          patch("time.time_ns", return_value=EPOCH_MS*1_000_000),
          redirect_stdout(output)):
        setup.main()
    raw = header.read_text()
    assert "ACCOUNT-SECRET" not in raw and "TOKEN" not in raw and "owner@example.com" not in raw
    assert "test-device-key" not in output.getvalue() and PASSWORD not in output.getvalue()
    assert header.stat().st_mode & 0o077 == 0
    # A failed replacement leaves the working header intact.
    with patch.object(Path, "replace", side_effect=OSError("disk full")):
        try:
            setup.write_header(header, user, lamps[:1])
        except OSError:
            pass
        else:
            raise AssertionError("Expected a write failure")
    assert header.read_text() == raw and not list(header.parent.glob(".AiDotConfig.h.*"))
    return dict(user=user, devices=lamps)


def receive(fd):
    buf = c.create_string_buffer(1032)
    n = lib.take(fd, buf)
    if not n:
        return None
    if fd == 0:
        return aes_decrypt_to_json(buf.raw[:n], DISCOVERY)
    magic, kind, length = struct.unpack(">HHI", buf.raw[:8])
    assert magic == 0x1EED and length == n-8
    msg = aes_decrypt_to_json(buf.raw[8:n], KEY)
    assert kind == (2 if msg["service"] == "test" else 1)
    return msg


def reply(code=200, asc=9):
    data = json.dumps({"ack": {"code": code}, "payload": {"ascNumber": asc}}).encode()
    body = aes_encrypt(data, KEY)
    return struct.pack(">HHI", 0x1EED, 1, len(body)) + body


def inject(fd, data, ip=0):
    lib.inject(fd, ip, data, len(data))


def run(config):
    lib.beginTest(transform)
    lib.reboot()
    assert lib.configured() == 4
    assert lib.label(0).decode() == config["devices"][0]["label"]
    for i in range(1, 5):
        assert lib.assignLamp(f"bulb-{i}".encode())
    assert not lib.valid(b'{"devices":[{}]}')
    invalid = dict(config)
    invalid["devices"] = [invalid["devices"][0]] * 2
    assert not lib.valid(json.dumps(invalid).encode())
    invalid["devices"] = [invalid["devices"][0]] * 5
    assert not lib.valid(json.dumps(invalid).encode())
    lib.reboot()
    assert all(lib.mapping(i) == 1 for i in range(4))
    lib.block(4)  # one stalled device
    lib.tick(0)
    probe = receive(0)
    assert probe["tst"] == EPOCH_MS
    with patch("time.time", return_value=(probe["tst"]+0.25)/1000):
        assert probe == DiscoverRequest.from_params(USER).to_dict()
    inject(0, aes_encrypt(b'{"payload":{"devId":"bulb-1"}}', DISCOVERY), 1)
    lib.tick(1)
    lib.tick(2)
    for i in (1, 2, 3):
        login = receive(i)
        expected = LoginRequest(seq=login["seq"], srcAddr=USER, deviceId=f"bulb-{i}",
                                payload=LoginPayload(userId=USER, password=PASSWORD,
                                                     timestamp=login["payload"]["timestamp"]))
        assert login == expected.to_dict()
    assert not lib.ready()
    inject(1, reply()[:3])
    inject(2, reply())
    inject(3, reply(403))
    lib.tick(3)
    assert lib.ready() and lib.rejected(2) and not receive(1)
    old = receive(2)
    assert old["method"] == "getDevAttrReq" and old["clientId"] == ""
    inject(1, reply()[3:11])
    lib.tick(4)
    assert not receive(1)
    inject(1, reply()[11:] + reply(200, 25))
    lib.tick(5)
    query = receive(1)
    assert query["method"] == "getDevAttrReq" and query["payload"]["ascNumber"] == 10
    lib.tick(6)
    assert receive(1) == PingRequest().to_dict()
    assert receive(2)["method"] == "getDevAttrReq"
    lib.mode(1, 10)
    assert lib.tick(10) == 2
    for i in (1, 2):
        msg = receive(i)
        action = DeviceActionRequest.from_params("setDevAttrReq", USER, f"bulb-{i}", PASSWORD,
                   25 if i == 1 else 10, {"OnOff": 1, "Dimming": 50, "RGBW": -16777216},
                   msg["seq"], device(i)["simpleVersion"]).to_dict()
        action["tst"] = EPOCH_MS + 10
        assert msg == action
    # An invalid phone time or a failed system call must leave the clock
    # approximate and the rejected lamp on its original backoff.
    assert not lib.synced()
    for bad in (b"", b"1780000000", b"1e12", b"-780000000123", b"178000000012x",
                b"17800000001234", b"1577836799999", b"4102444800000"):
        assert not lib.syncClock(bad, 12, 0)
    assert not lib.syncClock(b"1800000000789", 13, 1)
    assert not lib.synced()
    lib.tick(14)
    lib.tick(15)
    assert not receive(3)
    # First sync wakes the rejected bulb immediately, including discovery.
    epoch = 1800000000789
    assert lib.syncClock(str(epoch).encode(), 20, 0) and lib.synced()
    lib.tick(21)
    assert receive(0)["tst"] == epoch + 1
    lib.tick(22)
    login = receive(3)
    assert login["method"] == "loginReq"
    assert login["payload"]["timestamp"] == datetime.fromtimestamp(
        (epoch+2)/1000, timezone.utc).strftime("%Y-%m-%d %H:%M:%S.%f")
    # A clock change during a pending login should allow one quick retry if
    # the old timestamp is rejected. Healthy sockets stay open.
    corrected = 1790000000456
    assert lib.syncClock(str(corrected).encode(), 23, 0)
    inject(3, reply(403))
    lib.tick(24)
    lib.tick(25)
    lib.tick(26)
    login = receive(3)
    assert login["method"] == "loginReq"
    assert login["payload"]["timestamp"] == datetime.fromtimestamp(
        (corrected+3)/1000, timezone.utc).strftime("%Y-%m-%d %H:%M:%S.%f")
    inject(3, reply())
    lib.tick(27)
    assert not lib.rejected(2) and receive(3)["method"] == "getDevAttrReq"
    assert not receive(1) and not receive(2)
    assert lib.elapsed(27) == 17
    assert not lib.syncClock(b"bad", 28, 0) and lib.synced()
    lib.dim(0)
    assert lib.tick(109) == 0 and receive(1) is None
    assert lib.tick(110) == 2
    black = receive(1)
    assert black["payload"]["attr"] == {"OnOff": 0} and black["tst"] == corrected + 87
    receive(2)
    lib.dim(100)
    lib.mode(2, 125)
    lib.tick(210)
    assert receive(1)["payload"]["attr"]["OnOff"] == 1
    lib.tick(400)
    assert not receive(1)
    lib.mode(1, 401)
    lib.block(1)
    assert lib.tick(401) == 2
    assert not receive(1)
    lib.block(-1)
    lib.tick(5402)
    lib.tick(5403)
    assert receive(1)["method"] == "loginReq"
    inject(1, reply())
    lib.tick(5404)
    lib.tick(5405)
    lib.tick(5406)
    assert [receive(1)["method"] for _ in range(3)] == ["getDevAttrReq", "pingreq", "setDevAttrReq"]
    start = 6000
    for dt in (500, 200, 100, 67, 50):
        lib.rate(dt)
        for t in range(start, start + 3*dt):
            lib.dim(90)  # force revisions continuously
            paints = lib.tick(t)
            expected = (t-start) % dt == 0
            assert paints == (2 if expected else 0)
            msg = receive(1)
            assert bool(msg) == expected, (dt, t, expected, msg)
        # Keep fake time monotonic between settings.
        lib.mode(2, t+1)
        lib.tick(t+1)
        assert receive(1)["method"] == "setDevAttrReq"  # pause holds the current sample
        lib.mode(1, t+2)
        start = t+600
    lib.mode(0, 12000)
    lib.tick(12000)
    assert receive(1)["payload"]["attr"] == {"OnOff": 0}
    # All four TCP sessions and both UDP lamps online in the same frame.
    lib.reboot()
    assert not lib.synced()
    lib.tick(12100)
    assert receive(0)["tst"] == EPOCH_MS + 12100
    inject(0, aes_encrypt(b'{"payload":{"devId":"bulb-1"}}', DISCOVERY), 1)
    lib.tick(12101)
    lib.tick(12102)
    for fd in range(1, 5):
        assert receive(fd)["method"] == "loginReq"
        inject(fd, reply())
    lib.tick(12103)
    lib.tick(12104)
    for fd in range(1, 5):
        assert receive(fd)["method"] == "getDevAttrReq"
        assert receive(fd)["method"] == ("getDevAttrReq" if fd == 2 else "pingreq")
        assert not receive(fd)
    lib.mode(1, 12200)
    assert lib.tick(12200) == 2
    for fd in range(1, 5):
        assert receive(fd)["payload"]["attr"]["RGBW"] == -16777216
    # One invalid oversized frame only disconnects its own lamp.
    inject(3, struct.pack(">HHI", 0x1EED, 1, 65536))
    assert lib.tick(12250) == 2
    assert not receive(3) and receive(4)["method"] == "setDevAttrReq"
    lib.mode(0, 12251)
    lib.tick(12251)
    assert receive(4)["payload"]["attr"] == {"OnOff": 0}
    assert not lib.valid(b'{"devices":[]}')
    print("AiDot header, browser clock, login retries, SDK compatibility, mixed playback, limits and reconnect passed")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        directory = Path(tmp)
        bare = build(directory/"lifx.so")
        bare.beginTest(transform)
        bare.reboot()
        assert not bare.configured() and not bare.ready()
        print("LIFX-only build ignores legacy credentials")
        config = generate(directory/"AiDotConfig.h")
        lib = build(directory/"mixed.so")
        run(config)
