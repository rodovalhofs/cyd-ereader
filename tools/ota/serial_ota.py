#!/usr/bin/env python3
"""Atualiza o firmware do cyd-ereader pela serial, sem os botões BOOT/RST.

Uso:
  python tools/ota/serial_ota.py --port COM5 ping
  python tools/ota/serial_ota.py --port COM5 flash .pio/build/cyd2usb/firmware.bin
  python tools/ota/serial_ota.py --port COM5 flash outra.bin --force   # sem a checagem do SerialOta
  python tools/ota/serial_ota.py --port COM5 reset          # reinicia pelo pino EN (RTS)
  python tools/ota/serial_ota.py --port COM5 cmd "bench /books/x.txt 50" --wait 60

Protocolo: ver src/app/SerialOta.h. Só funciona se o firmware atual já tiver o SerialOta.
O flash recusa uma imagem sem o SerialOta (sem os textos "OTA READY" e "PONG cyd-ereader"): gravá-la
deixaria a placa sem OTA, e a próxima gravação voltaria a exigir USB com os botões. --force ignora.
DTR/RTS ficam desligados ao abrir a porta para não reiniciar a placa sem querer.
"""
import argparse
import hashlib
import sys
import time

import serial  # pyserial (vem com o PlatformIO)

CHUNK = 2048
# Textos que só existem numa imagem com o SerialOta (src/app/SerialOta.cpp).
OTA_MARKERS = (b"OTA READY", b"PONG cyd-ereader")


def missing_ota_markers(data: bytes) -> list[bytes]:
    return [m for m in OTA_MARKERS if m not in data]


def open_port(port: str, baud: int) -> serial.Serial:
    s = serial.Serial()
    s.port = port
    s.baudrate = baud
    s.timeout = 0.2
    s.dtr = False
    s.rts = False
    s.open()
    return s


def read_line(s: serial.Serial, timeout: float) -> str | None:
    end = time.time() + timeout
    buf = b""
    while time.time() < end:
        ch = s.read(1)
        if not ch:
            continue
        if ch == b"\n":
            return buf.decode("utf-8", "replace").rstrip("\r")
        buf += ch
    return None


def wait_for(s: serial.Serial, prefix: str, timeout: float, echo: bool = True) -> str | None:
    end = time.time() + timeout
    while time.time() < end:
        line = read_line(s, max(0.1, end - time.time()))
        if line is None:
            continue
        if line.startswith(prefix) or line.startswith(prefix.split()[0] + " FAIL"):
            return line
        if echo and line:
            print(f"  | {line}")
    return None


def cmd_ping(s: serial.Serial) -> int:
    s.reset_input_buffer()
    s.write(b"\nPING\n")
    line = wait_for(s, "PONG", 5)
    print(line or "sem resposta (firmware sem SerialOta, placa dormindo ou ocupada)")
    return 0 if line else 1


def cmd_reset(s: serial.Serial) -> int:
    s.rts = True
    time.sleep(0.15)
    s.rts = False
    print("pulso de reset enviado (EN via RTS)")
    return 0


def cmd_flash(s: serial.Serial, path: str, force: bool = False) -> int:
    data = open(path, "rb").read()
    missing = missing_ota_markers(data)
    if missing and not force:
        names = ", ".join(m.decode() for m in missing)
        print(f"recusado: {path} não tem o SerialOta (faltam: {names}). Gravar deixaria a placa sem OTA;")
        print("use --force se for mesmo isso (a próxima gravação vai exigir USB com os botões BOOT/RST).")
        return 2
    md5 = hashlib.md5(data).hexdigest()
    print(f"imagem: {path} ({len(data)} bytes, md5 {md5})")
    s.reset_input_buffer()
    s.write(f"\nOTA {len(data)} {md5}\n".encode())
    line = wait_for(s, "OTA READY", 10)
    if not line or "FAIL" in line:
        print(line or "sem resposta ao OTA")
        return 1
    t0 = time.time()
    sent = 0
    while sent < len(data):
        chunk = data[sent:sent + CHUNK]
        s.write(chunk)
        sent += len(chunk)
        ack = wait_for(s, "OTA ACK", 15, echo=False)
        if not ack or "FAIL" in ack:
            print(f"\nfalha em {sent} bytes: {ack}")
            return 1
        pct = 100 * sent // len(data)
        print(f"\r  enviando {pct:3d}% ({sent}/{len(data)})", end="", flush=True)
    print()
    line = wait_for(s, "OTA OK", 30)
    print(line or "sem confirmação final")
    if line and "OK" in line:
        print(f"concluído em {time.time() - t0:.1f} s; a placa está reiniciando na nova imagem")
        return 0
    return 1


def cmd_send(s: serial.Serial, text: str, wait: float) -> int:
    s.reset_input_buffer()
    s.write(f"\n{text}\n".encode())
    end = time.time() + wait
    while time.time() < end:
        line = read_line(s, max(0.1, end - time.time()))
        if line:
            print(line)
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", default="COM5")
    ap.add_argument("--baud", type=int, default=115200)
    sub = ap.add_subparsers(dest="action", required=True)
    sub.add_parser("ping")
    sub.add_parser("reset")
    f = sub.add_parser("flash")
    f.add_argument("image")
    f.add_argument("--force", action="store_true", help="grava mesmo sem o SerialOta na imagem")
    c = sub.add_parser("cmd")
    c.add_argument("text")
    c.add_argument("--wait", type=float, default=10)
    a = ap.parse_args()
    s = open_port(a.port, a.baud)
    try:
        if a.action == "ping":
            return cmd_ping(s)
        if a.action == "reset":
            return cmd_reset(s)
        if a.action == "flash":
            return cmd_flash(s, a.image, a.force)
        return cmd_send(s, a.text, a.wait)
    finally:
        s.close()


if __name__ == "__main__":
    sys.exit(main())
