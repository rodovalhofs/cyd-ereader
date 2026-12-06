#!/usr/bin/env python3
"""Atualiza o firmware do cyd-ereader pela serial, sem os botões BOOT/RST.

Uso:
  python tools/ota/serial_ota.py --port COM5 ping
  python tools/ota/serial_ota.py --port COM5 flash .pio/build/cyd2usb/firmware.bin           # o Leitor
  python tools/ota/serial_ota.py --port COM5 flash .pio/build/cyd2usb_net/firmware.bin       # a Rede
  python tools/ota/serial_ota.py --port COM5 flash leitor.bin rede.bin                       # os dois
  python tools/ota/serial_ota.py --port COM5 flash leitor.bin rede.bin --app leitor          # só o Leitor
  python tools/ota/serial_ota.py --port COM5 flash outra.bin --force   # sem a checagem do SerialOta
  python tools/ota/serial_ota.py --port COM5 app rede       # troca de firmware (leitor | rede)
  python tools/ota/serial_ota.py --port COM5 reset          # reinicia pelo pino EN (RTS)
  python tools/ota/serial_ota.py --port COM5 cmd "bench /books/x.txt 50" --wait 60
  python tools/ota/serial_ota.py --port COM5 put local.txt "/books/Contos/remoto.txt"   # grava no microSD

Dois firmwares na placa (0.7.0): o Leitor (app0) e a Rede (app1). Um app só grava o OUTRO slot, então o
flash orquestra sozinho: descobre o papel de cada .bin pelo marcador da imagem (offset 0x120), pergunta à
placa qual app está rodando (PING) e, se o alvo for o app em execução, troca para o outro antes ("APP"),
espera o PING, grava e, no fim, volta ao app que estava rodando. Com os dois .bin, grava primeiro o do app
que não está rodando. Uma placa com firmware antigo (sem "app=" no PONG) recebe as imagens sem papel, como
antes; a primeira imagem cai no slot livre e a segunda é gravada pelo app novo.

Protocolo: ver src/app/SerialOta.h (OTA, APP) e src/app/AppConsole.cpp (put). Só funciona se o firmware atual
já tiver o SerialOta (o put exige a 0.3.0 ou mais nova e roda no Leitor).
O flash recusa uma imagem sem o SerialOta (sem os textos "OTA READY" e "PONG cyd-ereader"): gravá-la
deixaria a placa sem OTA, e a próxima gravação voltaria a exigir USB com os botões. --force ignora.
DTR/RTS ficam desligados ao abrir a porta para não reiniciar a placa sem querer.
"""
import argparse
import hashlib
import re
import struct
import sys
import time

import serial  # pyserial (vem com o PlatformIO)

CHUNK = 2048
# Textos que só existem numa imagem com o SerialOta (src/app/SerialOta.cpp).
OTA_MARKERS = (b"OTA READY", b"PONG cyd-ereader")
# Marcador do papel (src/hal/AppSlots.cpp): .rodata_custom_desc, logo depois do esp_app_desc_t.
APP_MARKER_OFFSET = 0x120
APP_MARKER_MAGIC = 0x41445943  # "CYDA"
ROLES = {1: "leitor", 2: "rede"}
BOOT_WAIT_S = 30  # reinício + boot do outro app (inclui a conferência SHA-256 da imagem)


def missing_ota_markers(data: bytes) -> list[bytes]:
    return [m for m in OTA_MARKERS if m not in data]


def image_role(data: bytes) -> tuple[str | None, str]:
    """Papel ("leitor" | "rede") e versão gravados na imagem; (None, "") numa imagem sem marcador."""
    m = data[APP_MARKER_OFFSET:APP_MARKER_OFFSET + 48]
    if len(m) < 48:
        return None, ""
    magic, role = struct.unpack_from("<IB", m)
    if magic != APP_MARKER_MAGIC or role not in ROLES:
        return None, ""
    return ROLES[role], m[8:48].split(b"\0", 1)[0].decode("ascii", "replace")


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


def ping(s: serial.Serial, timeout: float = 5) -> str | None:
    s.reset_input_buffer()
    s.write(b"\nPING\n")
    return wait_for(s, "PONG", timeout, echo=False)


def running_app(pong: str | None) -> str | None:
    """"leitor" | "rede" pelo PONG; None num firmware antigo (sem "app=")."""
    m = re.search(r"\bapp=(\w+)", pong or "")
    return m.group(1) if m else None


def wait_app(s: serial.Serial, want: str | None, timeout: float = BOOT_WAIT_S) -> str | None:
    """Espera a placa voltar do reinício respondendo PING (e, se `want`, rodando esse app)."""
    end = time.time() + timeout
    time.sleep(1.5)
    while time.time() < end:
        line = ping(s, 2)
        if line and (want is None or running_app(line) == want):
            return line
        time.sleep(0.5)
    return None


def cmd_ping(s: serial.Serial) -> int:
    line = ping(s)
    print(line or "sem resposta (firmware sem SerialOta, placa dormindo ou ocupada)")
    return 0 if line else 1


def cmd_app(s: serial.Serial, want: str) -> int:
    """Troca de firmware: APP <papel>, depois espera o PING do outro app."""
    s.reset_input_buffer()
    s.write(f"\nAPP {want}\n".encode())
    line = wait_for(s, "APP OK", 10)
    if not line or "FAIL" in line:
        print(line or "sem resposta ao APP (firmware anterior à 0.7.0?)")
        return 1
    if "ja_rodando" in line:
        print(line)
        return 0
    # O firmware responde "APP OK" e só então tenta a troca: "APP trocando ..." antes do reinício ou
    # "APP FAIL <motivo>" (ausente, outro_firmware, invalido, ocupado) se ela não aconteceu.
    line = wait_for(s, "APP trocando", 10)
    if line and "FAIL" in line:
        print(line)
        return 1
    pong = wait_app(s, want)
    print(pong or f"a placa não voltou rodando {want} (APP FAIL? veja o log)")
    return 0 if pong else 1


def cmd_reset(s: serial.Serial) -> int:
    s.rts = True
    time.sleep(0.15)
    s.rts = False
    print("pulso de reset enviado (EN via RTS)")
    return 0


def send_image(s: serial.Serial, path: str, data: bytes, role: str | None) -> int:
    md5 = hashlib.md5(data).hexdigest()
    print(f"imagem: {path} ({len(data)} bytes, md5 {md5}, papel {role or 'sem marcador'})")
    s.reset_input_buffer()
    arg = f" {role}" if role else ""
    s.write(f"\nOTA {len(data)} {md5}{arg}\n".encode())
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


def cmd_flash(s: serial.Serial, paths: list[str], app: str | None, force: bool = False) -> int:
    images = []
    for path in paths:
        data = open(path, "rb").read()
        missing = missing_ota_markers(data)
        if missing and not force:
            names = ", ".join(m.decode() for m in missing)
            print(f"recusado: {path} não tem o SerialOta (faltam: {names}). Gravar deixaria a placa sem OTA;")
            print("use --force se for mesmo isso (a próxima gravação vai exigir USB com os botões BOOT/RST).")
            return 2
        role, build = image_role(data)
        if role:
            print(f"{path}: {role} {build}")
        images.append((path, data, role))
    roles = [r for _, _, r in images if r]
    if len(roles) != len(set(roles)):
        print("recusado: duas imagens com o mesmo papel")
        return 2
    if app and app != "ambos":
        images = [im for im in images if im[2] == app]
        if not images:
            print(f"nenhuma imagem com o papel {app}")
            return 2
    elif app == "ambos" and sorted(roles) != ["leitor", "rede"]:
        print("--app ambos pede as duas imagens (leitor e rede)")
        return 2

    pong = ping(s)
    if not pong:
        print("sem resposta ao PING (firmware sem SerialOta, placa dormindo ou ocupada)")
        return 1
    print(pong)
    original = running_app(pong)
    if original is None:
        # Firmware anterior à 0.7.0: sem papel no OTA (o parser antigo recusaria) e sem troca de app.
        if len(images) > 1:
            print("firmware antigo: gravando uma imagem por vez (a 2ª depois do reinício, pelo app novo)")
        path, data, _ = images[0]
        if send_image(s, path, data, None) != 0:
            return 1
        if len(images) == 1:
            return 0
        pong = wait_app(s, None)
        if not running_app(pong):
            print("a placa não voltou com um firmware 0.7.0+; grave a 2ª imagem depois")
            return 1
        images = images[1:]
        original = running_app(pong)

    # O app que não está rodando primeiro: com os dois, a placa termina no app em que estava.
    images.sort(key=lambda im: im[2] == original)
    for path, data, role in images:
        current = running_app(ping(s)) or original
        if role and role == current:
            other = "rede" if role == "leitor" else "leitor"
            print(f"o alvo ({role}) está rodando: trocando para {other} antes")
            if cmd_app(s, other) != 0:
                print(f"não deu para trocar para {other}: grave o {other} primeiro (ou a imagem completa pela USB)")
                return 1
        if send_image(s, path, data, role) != 0:
            return 1
        if not wait_app(s, role):
            print(f"a placa não voltou rodando {role or 'a imagem nova'}")
            return 1
    final = running_app(ping(s))
    if original and final and final != original:
        print(f"voltando ao {original}")
        return cmd_app(s, original)
    return 0


def cmd_put(s: serial.Serial, local: str, remote: str) -> int:
    """Grava um arquivo no microSD: "put <caminho> <bytes> <md5>", blocos de 2.048 B com "PUT ACK"."""
    data = open(local, "rb").read()
    if not data:
        print("arquivo vazio: nada a enviar")
        return 2
    if not remote.startswith("/"):
        print("o caminho no cartão precisa ser absoluto (ex.: /books/livro.txt)")
        return 2
    md5 = hashlib.md5(data).hexdigest()
    print(f"enviando {local} ({len(data)} bytes, md5 {md5}) -> {remote}")
    s.reset_input_buffer()
    s.write(f"\nput {remote} {len(data)} {md5}\n".encode())
    line = wait_for(s, "PUT READY", 10)
    if not line or "FAIL" in line:
        print(line or "sem resposta ao put (firmware sem o comando?)")
        return 1
    sent = 0
    while sent < len(data):
        chunk = data[sent:sent + CHUNK]
        s.write(chunk)
        sent += len(chunk)
        ack = wait_for(s, "PUT ACK", 15, echo=False)
        if not ack or "FAIL" in ack:
            print(f"\nfalha em {sent} bytes: {ack}")
            return 1
        print(f"\r  enviando {100 * sent // len(data):3d}% ({sent}/{len(data)})", end="", flush=True)
    print()
    line = wait_for(s, "PUT OK", 15)
    print(line or "sem confirmação final")
    return 0 if line and line.startswith("PUT OK") else 1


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
    f = sub.add_parser("flash", help="grava o Leitor, a Rede ou os dois (o papel vem do .bin)")
    f.add_argument("images", nargs="+", help="1 ou 2 .bin de app (cyd2usb = leitor, cyd2usb_net = rede)")
    f.add_argument("--app", choices=["leitor", "rede", "ambos"], help="qual gravar (padrão: todos os .bin dados)")
    f.add_argument("--force", action="store_true", help="grava mesmo sem o SerialOta na imagem")
    ap_app = sub.add_parser("app", help="troca de firmware na placa")
    ap_app.add_argument("role", choices=["leitor", "rede"])
    pu = sub.add_parser("put", help="grava um arquivo local no microSD da placa")
    pu.add_argument("local")
    pu.add_argument("remote", help="caminho absoluto no cartão, ex.: /books/livro.txt")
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
            return cmd_flash(s, a.images, a.app, a.force)
        if a.action == "app":
            return cmd_app(s, a.role)
        if a.action == "put":
            return cmd_put(s, a.local, a.remote)
        return cmd_send(s, a.text, a.wait)
    finally:
        s.close()


if __name__ == "__main__":
    sys.exit(main())
