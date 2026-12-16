# cyd-ereader

**Um leitor de e-books no estilo Kindle para o "Cheap Yellow Display" ESP32 (ESP32-2432S028).**

[![CI](https://github.com/rodovalhofs/cyd-ereader/actions/workflows/ci.yml/badge.svg)](https://github.com/rodovalhofs/cyd-ereader/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/rodovalhofs/cyd-ereader?include_prereleases&sort=semver)](https://github.com/rodovalhofs/cyd-ereader/releases)
[![Licença: GPL-3.0](https://img.shields.io/github/license/rodovalhofs/cyd-ereader)](LICENSE)
![Plataforma: ESP32](https://img.shields.io/badge/platform-ESP32-informational)

[English](README.md) | **Português**

O cyd-ereader transforma uma placa ESP32 barata com tela sensível ao toque de 2,8" num aparelho só para
leitura. A biblioteca fica no microSD, as páginas viram na hora e o aparelho lembra onde você parou em
cada livro.

<p align="center"><img src="docs/images/screens.png" alt="Tela de leitura nas cores claro, sépia e escuro, e o menu de leitura" width="860"></p>

## Funcionalidades

- **Leitura rápida.** A página vira em cerca de 20 ms (95% das viradas abaixo de 45 ms, para frente ou para
  trás) e o livro abre em cerca de 45 ms, medidos na placa.
- **Biblioteca no microSD.** Subpastas viram coleções, e o aparelho retoma cada livro de onde você parou.
  "Continuar lendo", no alto, abre o último livro, e os livros podem ser ordenados por título, pelos lidos
  mais recentemente ou por autor.
- **Marcadores** em TXT e EPUB: marque uma página pelo menu de leitura e volte a ela pela lista de
  marcadores.
- **EPUB 2 e 3** (sem DRM): títulos, citações, listas, negrito e itálico, sumário para saltar entre
  capítulos e progresso do livro inteiro. Na primeira abertura o livro é preparado uma vez (alguns
  segundos, com barra de progresso); depois abre na hora. A biblioteca mostra o título, o autor e a capa
  dos EPUBs já abertos. As ilustrações (JPEG e PNG, desde a 1.1.0) aparecem no texto na largura da página,
  com a legenda; segure o dedo numa delas para vê-la em tela cheia.
- **Mangá, manhwa e quadrinhos** (desde a 1.2.0), deitados e quadro a quadro, para os balões ficarem legíveis.
  O celular converte um CBZ/ZIP ou as imagens das páginas na página "Livros por Wi-Fi", no sentido da obra
  original (mangá da direita para a esquerda, manhwa em rolagem).
- **TXT em UTF-8 e Windows-1252**, com detecção automática.
- **Hifenização em português** (padrões de Liang do hyph-pt) nos EPUBs em português e nos TXT.
- **Tipografia confortável.** Literata na leitura em cinco tamanhos (13 a 22 px) e Noto Sans nos menus,
  as duas embutidas no firmware e com todos os acentos. Margens e entrelinha (três níveis cada) e
  justificação são ajustáveis, e mudar o layout mantém a sua página.
- **Cores de leitura.** Claro, sépia ou escuro, trocadas a qualquer momento pelo menu de leitura.
- **Sete temas** para a biblioteca e os menus, cinco deles da família Frutiger Aero (Aero Céu
  debaixo d'água, Aero Fruta, Aqua, Metro e Aero Noite), além do Clássico e do Natal, personalizáveis com as suas cores e imagens: veja
  [docs/themes.pt-BR.md](docs/themes.pt-BR.md).
- **Brilho** à mão ou automático pelo sensor de luz da placa.
- **Configurações no aparelho**: leitura, aparência, brilho, sons e vibração, tempos de energia e informações
  do sistema.
- **Economia de bateria.** A tela escurece e o aparelho dorme sozinho; um toque o acorda na mesma página.
  **Desligar** (no menu da biblioteca) o põe para dormir até você apertar BOOT ou RST.
- **Wi-Fi configurado no aparelho** (0.7.0): escolha a rede numa lista com a força do sinal, digite a senha
  num teclado na tela com acentos e símbolos, e até três redes ficam salvas. As funções de Wi-Fi ficam num
  firmware separado na mesma placa (veja [A Rede](#a-rede)); ao sair, você volta para onde estava.
- **Catálogos OPDS** (0.7.0; OPDS 2 na 1.1.0): navegue pelo Project Gutenberg (em português e completo), por livros em espanhol e em francês (dois catálogos) ou pelos seus
  catálogos (o calibre, por exemplo) listados em `/.cyd/catalogs.txt`, busque, veja o resumo e o tamanho e
  baixe o livro direto para `/books/Downloads`, com barra de progresso. O HTTPS é sempre verificado. Veja
  [docs/opds.md](docs/opds.md).
- **Envio de livros pelo Wi-Fi** (0.7.0): "Receber livros por Wi-Fi" mostra um endereço (e um QR code) para
  abrir em qualquer celular ou computador na mesma rede; arraste arquivos `.txt` e `.epub` para a página,
  escolha a coleção e eles vão direto para o microSD. Sem aplicativo e sem internet.
- **Atualização pela USB**, sem apertar BOOT/RST depois da primeira instalação (veja [Atualizar](#atualizar)).
- **Conversor no PC**: prepara de uma vez uma pasta inteira de EPUB, TXT e HTML para o cartão, consertando
  livros quebrados e convertendo TXT em codificações antigas: veja [docs/converter.md](docs/converter.md)
  (em inglês).

## Temas

<p align="center"><img src="docs/images/themes.png" alt="A biblioteca nos sete temas embutidos" width="760"></p>

Os estilos são inspirados nesses sistemas; nenhum logotipo ou recurso oficial é usado.

## O que você precisa

| Item | Observações |
|---|---|
| **ESP32-2432S028 "CYD2USB"** | A versão com **duas portas USB** (micro-USB e USB-C), tela de 240 × 320, toque resistivo |
| **Cartão microSD** | FAT32, até 32 GB |
| **Cabo USB com dados** | Cabo USB-C ↔ USB-C não funciona nesta placa; use USB-A ↔ USB-C ou micro-USB |
| **Wi-Fi de 2,4 GHz** (opcional) | Para os catálogos e o envio pelo Wi-Fi (WPA2 ou aberta; o ESP32 não tem 5 GHz) |

## Instalação

Instale pelo navegador: https://rodovalhofs.github.io/cyd-ereader

Ou instale à mão:

1. Baixe o `cyd-ereader-<versão>.bin` da [última versão](https://github.com/rodovalhofs/cyd-ereader/releases).
2. Grave no endereço `0x0` (a imagem leva os dois firmwares, o Leitor e a Rede):

   ```sh
   pip install esptool
   esptool --chip esp32 --port COM5 write-flash 0x0 cyd-ereader-1.2.0.bin
   ```

   No Linux e no macOS a porta é algo como `/dev/ttyUSB0`. Se não conectar, segure **BOOT**, toque em
   **RST**, solte **BOOT** e tente de novo.
3. Prepare o microSD:

   ```
   /books/        ← seus livros (subpastas viram coleções)
   ```

   As fontes de leitura vêm embutidas no firmware. Opcional: personalização de temas em
   `/.cyd/themes/` ([docs/themes.pt-BR.md](docs/themes.pt-BR.md)).

4. Coloque o cartão e ligue a placa. No primeiro boot, o aparelho pede a calibração do toque.

> Você também pode enviar livros para o aparelho pelo navegador: pela USB em
> https://rodovalhofs.github.io/cyd-ereader/send.html (firmware 0.3.0 ou mais novo, Chrome ou Edge), ou
> pelo Wi-Fi com **Menu > Livros por Wi-Fi > Receber livros por Wi-Fi** (firmware 0.7.0 ou mais novo, qualquer navegador).

## A Rede

Desde a 0.7.0 a placa leva dois firmwares lado a lado: o **Leitor** (biblioteca, leitura, configurações) e a
**Rede** (Wi-Fi, catálogos OPDS, downloads e recebimento de livros pelo Wi-Fi). Com o código de rede fora do
Leitor, toda a memória dele fica para os livros, e o Wi-Fi e o HTTPS têm a memória inteira quando rodam.

- **Menu > Livros por Wi-Fi** reinicia a placa na Rede, que conecta numa rede salva e abre o painel Wi-Fi com
  **Catálogos**, **Receber livros por Wi-Fi** e **Trocar rede**. A troca leva alguns segundos e mostra
  "Abrindo a Rede...".
- **Sair** (ou **Concluir**, ou **Ler agora** depois de um download) reinicia de volta no Leitor: na mesma
  coleção, no livro aberto na mesma página ou no livro que você acabou de baixar.
- Qualquer reinício, falta de energia, travamento ou sono na Rede volta ao Leitor. Se a Rede faltar ou estiver
  danificada, o Leitor mostra um aviso e continua funcionando.

## Atualizar

Com a 0.7.0 instalada, atualize os dois firmwares pela USB, sem apertar botões:

```sh
pip install pyserial
python tools/ota/serial_ota.py --port COM5 flash cyd-ereader-<versão>-leitor.bin cyd-ereader-<versão>-rede.bin
```

Cada firmware só grava o outro, então a ferramenta troca entre eles sozinha (a placa pode reiniciar duas ou
três vezes) e termina no firmware que estava rodando. `--app leitor` ou `--app rede` grava só um.
`python tools/ota/serial_ota.py --port COM5 app rede` troca de firmware à mão, e `ping` mostra qual está
rodando. Vindo da 0.6.0 ou anterior, use o mesmo comando: a primeira imagem entra como antes e a segunda é
gravada pelo firmware novo. Gravar a imagem completa em `0x0` (veja [Instalação](#instalação)) também funciona e
sempre restaura os dois.

## Roteiro

- [x] **0.1.0**: fundação (tela, toque, microSD, biblioteca com coleções, leitura de TXT, dormir)
- [x] **0.2.0**: desempenho (virada de página de ~1,9 s para ~25 ms), atualização pela USB
- [x] **0.3.0**: configurações, 5 tamanhos de fonte, brilho (manual e automático), 7 temas, cores de
  leitura claro/sépia/escuro, dormir e desligar
- [x] **0.4.0**: EPUB 2 e 3 (sem DRM), sumário, hifenização em português, capas na biblioteca
- [x] **0.5.0**: conversor no PC
- [x] **0.6.0**: marcadores, ordenação da biblioteca e "Continuar lendo", margens e entrelinha
- [x] **0.7.0**: Wi-Fi, catálogos OPDS (Project Gutenberg e outros), envio de livros pelo celular ou
  computador via Wi-Fi, num firmware Rede separado
- [x] **1.0.0**: instalador pelo navegador, guia de uso, binários prontos para gravar
- [x] **1.1.0**: ilustrações nos EPUBs, catálogos OPDS 2, um botão só para "Livros por Wi-Fi"
- [x] **1.2.0**: mangá, manhwa e quadrinhos quadro a quadro, convertidos no celular; catálogo do Komga

Fora dos planos: DRM, PDF, MOBI e catálogos com login.

## Compilar a partir do código

O firmware usa [PlatformIO](https://platformio.org/), o framework Arduino-ESP32 e o
[LovyanGFX](https://github.com/lovyan03/LovyanGFX).

```sh
pio run -e cyd2usb                 # compila o Leitor (app0)
pio run -e cyd2usb_net             # compila a Rede (app1)
pio run -e cyd2usb -t upload       # grava o Leitor pela USB
pio run -e cyd2usb_net -t upload   # grava a Rede pela USB (vai para o app1)
pio test -e native                 # testes no computador (precisa de GCC)
```

O fluxo de desenvolvimento está no [CONTRIBUTING.md](CONTRIBUTING.md).

## Versões

As versões seguem o [Versionamento Semântico](https://semver.org/lang/pt-BR/). A versão aparece no boot e
na tela de diagnóstico. As mudanças estão no [CHANGELOG](CHANGELOG.md).

## Licença

O cyd-ereader é software livre sob a [GNU GPL v3.0](LICENSE).

**Créditos:**
- Fontes: [Literata](https://github.com/googlefonts/literata) e
  [Noto Sans](https://github.com/notofonts/latin-greek-cyrillic), SIL Open Font License 1.1 (veja
  [`data/fonts/OFL.txt`](data/fonts/OFL.txt)).
- Gráficos: [LovyanGFX](https://github.com/lovyan03/LovyanGFX), licença FreeBSD.
- Hifenização: padrões do português do [hyph-pt](https://github.com/hyphenation/tex-hyphen) (hyph-utf8),
  licença BSD de 3 cláusulas.

Os avisos completos das licenças de terceiros estão em [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Este projeto não tem relação com a Amazon, o Kindle ou os fabricantes da placa.
