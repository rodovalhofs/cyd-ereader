#!/usr/bin/env bash
# Issue #45: o Leitor e a Rede dividem a memória RTC (o noinit atravessa o esp_restart da troca de app; o sono
# de um acorda no outro). Um símbolo na RTC presente nos dois ELFs precisa ter o mesmo endereço e tamanho;
# senão um app lê o dado do outro deslocado. Uso: tools/rtc-layout.sh [leitor.elf] [rede.elf]
set -euo pipefail
export LC_ALL=C  # sort e join com a mesma ordem
cd "$(dirname "$0")/.."
a=${1:-.pio/build/cyd2usb/firmware.elf}
b=${2:-.pio/build/cyd2usb_net/firmware.elf}
nm=$(ls ~/.platformio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32-elf-nm* | head -n 1)
# Símbolos com tamanho na RTC lenta (0x50000000..0x50001fff) e na rápida (0x3ff80000..0x3ff81fff, 0x400c0000..).
rtc() { "$nm" -S --defined-only "$1" | awk 'NF == 4 && $1 ~ /^(5000[01]|3ff8[01]|400c[01])/ {print $4, $1, $2}' | sort; }
join <(rtc "$a") <(rtc "$b") | awk '
  { n++ }
  $2 != $4 || $3 != $5 { printf "RTC diverge: %s leitor=%s+%s rede=%s+%s\n", $1, $2, $3, $4, $5; bad++ }
  END {
    if (n == 0) { print "RTC: nenhum simbolo em comum (ELF errado?)"; exit 1 }
    if (bad) exit 1
    printf "RTC ok: %d simbolos em comum com o mesmo endereco e tamanho\n", n
  }'
