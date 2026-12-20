"""Read a temporary setup code from one explicitly selected ESP32-S3 USB port.
SPDX-License-Identifier: MIT
pyserial>=3.5 is needed only when opening a port.
"""
import argparse
import re
import sys
import time

REQUEST = b"\nLP-PAIR?\n"
RESPONSE = re.compile(rb"LPSETUP (LittlePaw-(?:Mini|Full)-[0-9a-f]{6}) ([A-HJ-NP-Z2-9]{12})")


def parse(line):
    result = RESPONSE.fullmatch(line.strip(b"\r\n"))
    if result is not None:
        return tuple(part.decode("ascii") for part in result.groups())
    return None


def native_ports():
    from serial.tools.list_ports import comports
    return [port.device for port in comports()
            if (port.vid, port.pid) == (0x303A, 0x1001)]


def query(stream, seconds=7.0):
    stop = time.monotonic() + seconds
    next_poll = 0.0
    pending = bytearray()
    while time.monotonic() < stop:
        if time.monotonic() >= next_poll:
            stream.write(REQUEST)
            next_poll = time.monotonic() + 0.9
        pending.extend(stream.read(128))
        while b"\n" in pending:
            line, _, pending = pending.partition(b"\n")
            found = parse(line)
            if found:
                return found
        if len(pending) > 512:
            pending.clear()
    raise TimeoutError("No setup reply")


def read(port):
    import serial
    if port not in native_ports():
        raise ValueError("Choose an ESP32-S3 native USB Serial/JTAG port")
    # Use the native USB console. No reset pulse, bootloader or flash command.
    with serial.Serial(port=None, baudrate=115200, timeout=0.20, write_timeout=1) as dev:
        dev.port = port
        dev.dtr = False
        dev.rts = False
        dev.open()
        dev.reset_input_buffer()
        return query(dev)


def main():
    p = argparse.ArgumentParser(description="小爪 · 通过 USB 查看当前配网码")
    p.add_argument("--port", help="使用明确指定的小爪原生 USB 串口")
    args = p.parse_args()
    if not args.port:
        print("可选 USB 端口", *native_ports())
        print("只连接待配网的板子，用 --port 指定上面的端口。不会自动打开设备。")
        return 0
    try:
        name, code = read(args.port)
    except Exception:
        print("未取得配网码。确认板子正处于配网模式，关闭占用串口的程序再试。")
        return 1
    print("临时热点", name)
    print("本次配网码", code)
    print("请勿截图或转发。热点关闭后失效。")
    return 0


if __name__ == "__main__":
    sys.exit(main())

