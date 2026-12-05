# Checklist de validação na placa — Fase 1

> Roteiro manual para validar a Fase 1 (fundação) na placa CYD2USB real. Cada item traz os passos, o
> resultado esperado e um campo para o valor medido. Preencha os campos à mão, na cópia de trabalho deste
> arquivo ou num registro local.
>
> **Metas são propostas.** Os valores marcados como "meta proposta" vêm de `docs/requisitos.md` §5 e **não
> foram medidos**. Só o que for medido na placa vale como resultado.

## Sumário

0. [Preparação](#0-preparação)
1. [Tela e cores](#1-tela-e-cores) (RF-01)
2. [Toque e calibração](#2-toque-e-calibração) (RF-02, M-12)
3. [microSD](#3-microsd) (RF-03, RF-12)
4. [Biblioteca e coleções](#4-biblioteca-e-coleções) (RF-04, M-01)
5. [Abrir TXT e acentos](#5-abrir-txt-e-acentos) (RF-05, RF-10, RF-12, M-05)
6. [Paginação e virada de página](#6-paginação-e-virada-de-página) (RF-06, RF-07, M-02, M-04)
7. [Posição, progresso e retomada](#7-posição-progresso-e-retomada) (RF-08, RF-09, RF-10)
8. [Diagnóstico](#8-diagnóstico) (RF-11, M-08, RNF-03)
9. [Virada automática de 2.000 páginas](#9-virada-automática-de-2000-páginas) (M-09)
10. [Energia: escurecer, apagar, dormir e acordar](#10-energia) (RF-48, RF-41, M-15, M-16)
11. [Bateria](#11-bateria) (RF-47, RNF-19)
12. [Perguntas de hardware em aberto](#12-perguntas-de-hardware-em-aberto) (P-01, P-07, P-10, P-12)
13. [Registro final](#13-registro-final)
14. [Desempenho: bancada serial e comparação A/B](#14-desempenho-bancada-serial-e-comparação-ab) (issue #3, M-02)

---

## 0. Preparação

### 0.1 Material

- [ ] Placa CYD2USB (ESP32-2432S028, versão com duas portas USB).
- [ ] **Cabo USB com dados.** O RF-44 registra que um cabo USB-C↔USB-C não funciona no CYD2USB [F1].
- [ ] Cartão microSD de até 32 GB (PR-03), classe 10 (requisitos §5), formatado em FAT32.
- [ ] Leitor de microSD para o PC.
- [ ] Multímetro (tensão CC e continuidade).
- [ ] Cronômetro (de celular, com precisão de 0,1 s, ou vídeo com marcador de tempo).
- [ ] Computador Windows 11 com Python 3.12 e PlatformIO Core.

### 0.2 Preparar o microSD

1. Formate o cartão em **FAT32**. Não use exFAT.
2. Gere o corpus de TXT (a partir da raiz do repositório):

   ```
   python -I tools/fixtures/gen_txt_corpus.py
   ```

   Os arquivos ficam em `test/fixtures/txt/`. Esse gerador já existe no repositório.
3. Crie a estrutura abaixo no cartão. A pasta `/.cyd/` é criada pelo firmware. Não crie os arquivos dela
   à mão, exceto a pasta `fonts/`.

   ```
   /books/
     pt_conto_utf8.txt
     pt_conto_utf8_bom.txt
     pt_conto_utf8_crlf.txt
     pt_conto_utf8_cr.txt
     pt_conto_cp1252.txt
     pt_conto_iso8859-1.txt
     utf8_invalido.txt
     charset_latin1_latinA_tipografia.txt
     palavras_longas.txt
     vazio.txt                         (0 bytes, para RF-12)
     .oculto/
       nao_deve_aparecer.txt           (pasta oculta, RF-04)
     Contos/                           (coleção, P-06)
       pt_conto_cp1252.txt
       Subcoleção Ação/                (subcoleção)
         so_espacos.txt
     Ação.txt                          (para a ordem pt-BR, ver §4)
     Acesso.txt
     Conversação sobre a árvore do jardim.txt   (nome longo com acentos, P-10)
     Eco.txt
     Éden.txt
     zebra.txt
     Zumbi.txt
   /.cyd/
     fonts/
       literata-17.vlw       (de data/fonts/; gerada por tools/fontgen)
       literata-20.vlw       (idem; é o padrão de leitura)
       OFL.txt
   ```

   Nota: as fontes VLW já estão no repositório, em `data/fonts/` (`literata-17.vlw`, `literata-20.vlw` e
   `OFL.txt`), geradas por `python tools/fontgen/fontgen.py` (não use `-I`: o `freetype-py` fica no
   site-packages do usuário). Copie `data/fonts/*` para `/.cyd/fonts/` no cartão. A fonte padrão de leitura
   é `literata-20.vlw`; se ela faltar, o App tenta as demais antes de seguir sem fonte de leitura.
4. Copie os arquivos de `test/fixtures/txt/` para os caminhos acima, com o mesmo nome. Os arquivos
   `Ação.txt`, `Acesso.txt`, `Eco.txt`, `Éden.txt`, `zebra.txt`, `Zumbi.txt`, `Conversação...txt` e os da
   subpasta `Contos/` são **arquivos de teste de ordenação e de nomes**: podem ter qualquer conteúdo
   pequeno, por exemplo uma cópia de `pt_conto_utf8.txt`.
5. Para testar um TXT grande (M-05, até 10 MB), copie `pt_conto_utf8.txt` várias vezes até chegar a
   cerca de 10 MB, com um nome como `grande_10mb.txt`. O repositório **não traz gerador** para esse
   arquivo, então o método de criação fica por conta de quem executa o teste.
6. Ejete o cartão com segurança e insira na placa.

### 0.3 Gravar o firmware

Execute na raiz do repositório:

```
python -m platformio run -e cyd2usb
python -m platformio run -e cyd2usb -t upload
python -m platformio device monitor -b 115200
```

- O primeiro comando compila. O segundo grava. O terceiro abre o monitor serial a 115200 baud.
- Se houver mais de uma porta COM, use `-p COMx` (por exemplo `-p COM5`) nos comandos de gravação e de
  monitor.
- Os nomes do ambiente (`cyd2usb`) e a velocidade (115200) vêm de `docs/arquitetura.md` §16.3. Os
  nomes conferem com o `platformio.ini` do repositório (ambientes `cyd2usb` e `native`).
- Os parâmetros de `run -e`, `-t upload`, `-p` e `device monitor -b` foram conferidos com
  `python -m platformio <comando> --help` (PlatformIO Core 6.2.0). A compilação do
  ambiente `cyd2usb` foi verificada no PC; a gravação e o monitor dependem da placa e ainda não foram
  exercitados.

**Resultado esperado:** a compilação termina sem erro, a gravação termina com "Hard resetting", e o
monitor mostra a linha de versão do firmware (`cyd-ereader <versão+build> reset=...`, por exemplo
`cyd-ereader 0.2.0+g1a2b3c4 reset=energia`; política em [`versionamento.md`](versionamento.md)).

#### 0.3.1 Gravar pela serial, sem os botões (OTA)

Depois que a placa tiver um firmware com o OTA pela serial (todos a partir da issue #3, nos dois ambientes
`cyd2usb` e `cyd2usb_legacy`), grave os próximos sem apertar BOOT/RST:

```
python tools/ota/serial_ota.py --port COM5 ping
python tools/ota/serial_ota.py --port COM5 flash .pio/build/cyd2usb/firmware.bin
python tools/ota/serial_ota.py --port COM5 flash .pio/build/cyd2usb_legacy/firmware.bin
```

- `ping` deve responder `PONG cyd-ereader <versão+build>` (ex.: `PONG cyd-ereader 0.2.0+g1a2b3c4`). Sem
  resposta: placa dormindo (acorde pelo toque ou BOOT), firmware sem OTA ou porta ocupada pelo monitor
  (feche o monitor antes).
- `flash` manda a imagem em blocos de 2.048 B confirmados um a um; a placa só troca de imagem se o MD5
  bater, responde `OTA OK` e reinicia na nova versão. O livro aberto tem o progresso gravado antes.
- O OTA funciona em qualquer tela (biblioteca, leitura, diagnóstico, mensagens, sem cartão), na tela de
  instruções da calibração (até alguém tocar para começar) e também quando o display não inicia. Não
  funciona durante os 4 alvos da calibração (rotina bloqueante da LovyanGFX, só com alguém tocando),
  durante um `bench` em andamento nem com a placa em sono profundo.
- `flash` recusa uma imagem sem o OTA (sem os textos `OTA READY` e `PONG cyd-ereader`), que deixaria a
  placa sem OTA; `--force` grava assim mesmo.
- **Volta automática (rollback):** o Arduino-ESP32 3.3.12 vem com `CONFIG_APP_ROLLBACK_ENABLE=y`. A imagem
  nova só é validada no 1º laço completo do firmware (linha `OTA imagem nova validada` na serial); se ela
  travar ou reiniciar antes disso, o próximo reset volta à imagem anterior.
- **Recuperação remota** (placa sem resposta ao `ping`, por exemplo parada com o display em falha e já
  dormindo): `python tools/ota/serial_ota.py --port COM5 reset` (pulso no EN pelo RTS) e, logo em seguida,
  `flash`. Com o display em falha o firmware atende PING/OTA/REBOOT por 60 s depois do boot e continua
  acordado enquanto houver tráfego na serial (última linha há menos de 30 s).
- O caminho `.pio/build/...` vale para o diretório de build padrão; se usar `PLATFORMIO_BUILD_DIR`,
  troque pelo diretório escolhido.
- **Todo firmware gravado daqui em diante precisa manter o OTA** (`src/app/SerialOta.*`); senão a
  próxima gravação volta a exigir os botões.

---

## 1. Tela e cores

**Requisito:** RF-01. **Premissas:** PR-01, PR-02. **Pergunta:** P-01.

- [ ] **1.1 Detecção do painel.** Ligue a placa e abra a tela de diagnóstico (§8, seção "Tela").
  - **Esperado:** o painel aparece como ST7789 (ID `0x85`) ou ILI9341 (ID `0x00`), conforme o lote da
    placa. O firmware escolhe pelo ID.
  - **Medido:** painel ______ | ID lido ______ | perfil forçado (sim/não) ______

- [ ] **1.2 Teste de cores.** Abra "Teste de cores" no diagnóstico.
  - **Esperado:** cinco faixas com legenda: vermelho, verde, azul, branco e preto. Vermelho aparece
    vermelho (não azul, que indicaria ordem BGR/RGB trocada). Branco e preto sem tom dominante.
  - **Medido:** vermelho ______ | verde ______ | azul ______ | branco ______ | preto ______

- [ ] **1.3 Orientação.** Verifique o texto da tela de teste e da biblioteca.
  - **Esperado:** a tela está em retrato, 240 × 320, com o texto legível de pé, sem espelhamento.
  - **Medido:** orientação ok (sim/não) ______ | observação ______

- [ ] **1.4 Alinhamento do toque em retrato (P-01).** Toque nos quatro cantos e no centro da tela
  de teste (ou na tela de precisão, §2).
  - **Esperado:** o ponto de toque corresponde ao lado tocado. Se o eixo estiver invertido, registre
    qual eixo e não prossiga sem anotar.
  - **Medido:** canto superior esquerdo ______ | inferior direito ______ | eixo invertido (sim/não) ______

- [ ] **1.5 Frequência de escrita.** Anote a frequência SPI mostrada no diagnóstico (ADR-0002: 80 MHz no
  ST7789, 40 MHz no ILI9341).
  - **Medido:** ______ MHz

---

## 2. Toque e calibração

**Requisito:** RF-02. **Meta:** M-12, precisão de toque ≥ 95% em alvos de 40 × 40 px (meta proposta;
19 de 20 toques).

- [ ] **2.1 Calibração guiada.** Abra a recalibração (gesto no boot ou "Recalibrar" no diagnóstico), solte,
  leia as instruções, toque na tela para começar (o toque só vale depois de ~3 s) e siga os alvos.
  Enquanto as instruções estão na tela, `ping` pela serial deve responder (OTA alcançável).
  - **Esperado:** a calibração termina sem erro e mostra confirmação.
  - **Medido:** concluiu (sim/não) ______

- [ ] **2.2 Persistência.** Desligue a placa, religue e confira no diagnóstico que a calibração está
  presente.
  - **Esperado:** a calibração foi salva na NVS e reaproveitada no boot, sem recalibrar.
  - **Medido:** calibração presente após religar (sim/não) ______

- [ ] **2.3 Teste de precisão (M-12).** Abra "Teste de precisão" no diagnóstico. São 20 alvos de 40 × 40 px
  espalhados pela tela. Toque em cada alvo e registre se o toque caiu dentro dele.
  - **Esperado:** pelo menos **19 de 20** acertos (≥ 95%, meta proposta).
  - **Medido:** acertos ______ / 20 | alvos errados (números) ______

- [ ] **2.4 Feedback de toque (M-04).** Toque num item de menu.
  - **Esperado:** feedback visual em até 100 ms (meta proposta). A medição é por observação ou por vídeo em
    câmera lenta. **Não há método de medição automática no repositório.**
  - **Medido:** observação ______ | método usado ______

---

## 3. microSD

**Requisitos:** RF-03, RF-12. **Pergunta:** P-10 (ver §12).

- [ ] **3.1 Sem cartão.** Ligue a placa sem cartão no slot.
  - **Esperado:** a mensagem "Insira o cartão microSD" e o botão "Tentar de novo". A placa **não** reinicia
    em loop.
  - **Medido:** mensagem exibida (sim/não) ______ | reiniciou (sim/não) ______

- [ ] **3.2 Inserir e tentar de novo.** Com a mensagem da 3.1 na tela, insira o cartão e toque em
  "Tentar de novo".
  - **Esperado:** a placa monta o cartão e abre a biblioteca.
  - **Medido:** chegou à biblioteca (sim/não) ______ | tempo até a biblioteca ______ s

- [ ] **3.3 Cartão ilegível.** Insira um cartão não formatado (ou outro sistema de arquivos, como exFAT) e
  toque em "Tentar de novo".
  - **Esperado:** a mensagem de cartão aparece de novo, sem reiniciar.
  - **Medido:** mensagem (sim/não) ______ | reiniciou (sim/não) ______

- [ ] **3.4 Remoção durante a leitura (RF-12).** Abra um TXT. Com o livro aberto, retire o cartão.
  - **Esperado:** mensagem curta em PT-BR e um caminho de volta. Sem reinício.
  - **Medido:** mensagem ______ | reiniciou (sim/não) ______

- [ ] **3.5 Arquivo de 0 byte (RF-12).** Abra `vazio.txt`.
  - **Esperado:** mensagem curta em PT-BR e volta à biblioteca. Sem reinício.
  - **Medido:** mensagem ______ | reiniciou (sim/não) ______

---

## 4. Biblioteca e coleções

**Requisito:** RF-04. **Meta:** M-01 (boot, meta proposta ≤ 3 s, até 200 livros; nesta fase o índice ainda
não existe, então a medição é parcial, ver §12 e `requisitos.md` §9.2).

- [ ] **4.1 Raiz e coleções.** Abra a biblioteca.
  - **Esperado:** primeiro as coleções (`Contos`, `Subcoleção Ação` dentro de `Contos` aparece só ao
    entrar), depois os livros soltos. Os arquivos da pasta `.oculto/` **não** aparecem.
  - **Medido:** ordem da raiz ______ | `.oculto` aparece (sim/não) ______

- [ ] **4.2 Entrar e voltar.** Toque em `Contos`, depois em `Subcoleção Ação`, e use o botão de voltar até
  a raiz.
  - **Esperado:** cada toque entra na coleção; o botão de voltar sobe um nível por vez.
  - **Medido:** chegou à subcoleção (sim/não) ______ | voltou à raiz (sim/não) ______

- [ ] **4.3 Ordem pt-BR.** Na raiz, confira a ordem dos livros soltos.
  - **Esperado:** primeiro `Contos/`, depois os livros, em ordem alfabética sem diferenciar acentos nem
    caixa (RF-04). Ordem esperada dos livros soltos (chave entre parênteses):
    1. `Ação.txt` (acao)
    2. `Acesso.txt` (acesso)
    3. `charset_latin1_latinA_tipografia.txt` (charset)
    4. `Conversação sobre a árvore do jardim.txt` (conversacao)
    5. `Eco.txt` (eco)
    6. `Éden.txt` (eden)
    7. `palavras_longas.txt` (palavras)
    8. `pt_conto_cp1252.txt`, `pt_conto_iso8859-1.txt`, `pt_conto_utf8.txt`, `pt_conto_utf8_bom.txt`,
       `pt_conto_utf8_cr.txt`, `pt_conto_utf8_crlf.txt` (pt_conto...)
    9. `utf8_invalido.txt` (utf8), `vazio.txt` (vazio), `zebra.txt` (zebra), `Zumbi.txt` (zumbi)

  Nota: entre arquivos que diferem só em pontuação (`pt_conto_utf8.txt` × `pt_conto_utf8_bom.txt`), a
  ordem depende da regra de comparação. Registre o resultado observado sem tratá-lo como falha, a menos
  que a regra adotada seja diferente da documentada.
  - **Medido:** pares fora de ordem ______ | acentos exibidos corretamente (sim/não) ______

- [ ] **4.4 Nomes acentuados e longos (P-10).** Localize `Conversação sobre a árvore do jardim.txt`.
  - **Esperado:** o nome aparece completo, com acentos corretos, e o livro abre.
  - **Medido:** nome exibido ______ | abre (sim/não) ______

- [ ] **4.5 Aceite de 50 arquivos.** Copie 50 TXT com nomes acentuados, distribuídos entre a raiz e 2
  coleções (uma com subcoleção), e confira que todos aparecem, no lugar e na ordem certos.
  - **Esperado:** os 50 aparecem (requisito de aceite de RF-04).
  - **Medido:** arquivos listados ______ / 50

- [ ] **4.6 Boot até a biblioteca (M-01).** Cronometre do momento em que a alimentação é ligada até a
  biblioteca aparecer na tela. Repita 5 vezes e registre todos os valores.
  - **Esperado:** meta proposta ≤ 3 s. Com 5 repetições não há percentil 95 confiável: registre máximo e
    média.
  - **Medido:** tempos ______ s | máximo ______ s | média ______ s | cartão com quantos livros ______

---

## 5. Abrir TXT e acentos

**Requisitos:** RF-05, RF-10, RF-12. **Meta:** M-05 (abrir TXT de até 10 MB até a página salva, meta
proposta ≤ 1,5 s). **Pergunta:** P-05 (CP1252 no aparelho), ADR-0005.

Para cada arquivo, abra o livro e confira os caracteres na primeira página.

| # | Arquivo | Esperado | Medido (ok / problema) |
|---|---|---|---|
| 5.1 | `pt_conto_utf8.txt` | Acentos corretos (ç, ã, é, ê, ó, â), sem caracteres quebrados | |
| 5.2 | `pt_conto_utf8_bom.txt` | Igual ao 5.1; o BOM **não** aparece como caractere | |
| 5.3 | `pt_conto_cp1252.txt` | Acentos corretos (lido como CP1252, RF-05) | |
| 5.4 | `pt_conto_iso8859-1.txt` | Acentos corretos nos caracteres imprimíveis (RF-05) | |
| 5.5 | `utf8_invalido.txt` | Sequências inválidas viram o caractere substituto, sem travar | |
| 5.6 | `charset_latin1_latinA_tipografia.txt` | Latin-1, Latin Extended-A e pontuação (– — ‘ ’ “ ” … e hífen suave) aparecem; glifo ausente vira substituto visível, sem travar (RNF-11) | |
| 5.7 | `pt_conto_utf8_crlf.txt` | Parágrafos preservados, sem quebra no meio de frase | |
| 5.8 | `pt_conto_utf8_cr.txt` | Parágrafos preservados. **Comportamento a confirmar:** o ADR-0005 não trata CR isolado | |
| 5.9 | `palavras_longas.txt` | Palavras maiores que a linha são cortadas; nenhuma linha passa da margem (RF-06) | |
| 5.10 | `pt_conto_cp1252.txt` **e** `pt_conto_utf8.txt` | O mesmo texto nos dois formatos mostra os mesmos acentos | |

- [ ] **5.11 Tempo de abertura (M-05).** Abra o arquivo de ~10 MB (§0.2, passo 5). Cronometre do toque até a
  página exibida. Repita 5 vezes.
  - **Esperado:** meta proposta ≤ 1,5 s até a página salva. O tempo não deve crescer com o tamanho do
    arquivo (TXT vai direto ao deslocamento salvo, ADR-0005).
  - **Medido:** tempos ______ s | máximo ______ s | tamanho do arquivo ______ MB

- [ ] **5.12 Percentual na primeira página (RF-10).**
  - **Esperado:** 0% no rodapé.
  - **Medido:** ______ %

- [ ] **5.13 Percentual na última página (RF-10).** Avance até o fim do livro.
  - **Esperado:** 100% no rodapé.
  - **Medido:** ______ %

---

## 6. Paginação e virada de página

**Requisitos:** RF-06, RF-07. **Metas:** M-02 (≤ 300 ms p95; desejável ≤ 200 ms, metas propostas), M-04.

- [ ] **6.1 Quebra de linha (RF-06).** Inspecione visualmente 20 páginas de `pt_conto_utf8.txt`.
  - **Esperado:** quebra entre palavras. Só corta palavra maior que a linha. Nenhuma linha passa da margem.
  - **Medido:** páginas inspecionadas ____ / 20 | problemas (números de página) ______

- [ ] **6.2 Avançar 10, voltar 10 (RF-07).** Na primeira página de `pt_conto_utf8.txt`, anote a primeira
  linha. Toque na zona direita 10 vezes. Depois toque na zona esquerda 10 vezes.
  - **Esperado:** a primeira linha volta a ser exatamente a anotada (critério do roadmap, Fase 1).
  - **Medido:** primeira linha antes ______ | depois ______ | iguais (sim/não) ______

- [ ] **6.3 Voltar exatamente uma página.** Avance 3 páginas e volte 1. Compare com a página 2.
  - **Esperado:** a página exibida é a anterior, com a mesma primeira linha da página 2.
  - **Medido:** ok (sim/não) ______

- [ ] **6.4 Virada (M-02).** Use a virada manual ou a automática de §9 e registre tempos com p95.
  - **Esperado:** toque solto até página completa ≤ 300 ms (p95, meta proposta; desejável ≤ 200 ms).
  - **Medido:** p95 ______ ms | máximo ______ ms | amostras ______ (use pelo menos 50 para p95; ver §8)

- [ ] **6.5 Feedback do toque (M-04)**. Ver §2.4.

---

## 7. Posição, progresso e retomada

**Requisitos:** RF-08, RF-09, RF-10. **Relacionado:** ADR-0012 (troca segura, RNF-07).

- [ ] **7.1 Retomada após desligar.** Abra `pt_conto_utf8.txt`, avance 5 páginas, espere 3 s, corte a
  alimentação da placa por pelo menos 5 s e religue. Abra o livro.
  - **Esperado:** a mesma página aparece (RF-08).
  - **Medido:** página retomada igual (sim/não) ______ | página de origem ______ | página após religar ______

- [ ] **7.2 Retomada após sair e voltar.** Abra um livro, avance 3 páginas, abra o menu (toque central),
  escolha "Voltar à biblioteca", abra o mesmo livro.
  - **Esperado:** a mesma página, sem perda de posição (RF-09).
  - **Medido:** ok (sim/não) ______

- [ ] **7.3 Retomada de outro livro.** Abra dois livros em sequência, avançando páginas em cada um. Religue
  e abra o primeiro.
  - **Esperado:** cada livro volta à própria posição (progresso por `BookId`, ADR-0012).
  - **Medido:** ok (sim/não) ______

- [ ] **7.4 Percentual de posição intermediária (RF-10).** Em uma página do meio de `pt_conto_utf8.txt`,
  confira o percentual.
  - **Esperado:** próximo da posição relativa no arquivo (bytes ÷ tamanho), arredondado.
  - **Medido:** ______ %

---

## 8. Diagnóstico

**Requisitos:** RF-11, RNF-03, RF-01, RF-02. **Metas:** M-08 (heap em leitura), M-01, M-02, M-04.

Abra o diagnóstico pelo botão da biblioteca ou pelo menu de leitura. As seções estão em
`docs/arquitetura.md` §16.7.

- [ ] **8.1 Campos presentes.** Confira as seções: Sistema (versão, motivo do último reset, tempo ligado,
  versão do core), Tela, Toque, SD, Heap, Tempos, Energia.
  - **Esperado:** todas aparecem e são rolagem por páginas.
  - **Medido:** versão ______ | motivo do reset ______ | versão do core ______

- [ ] **8.2 Heap (RNF-03).** Anote os valores das sondas com `HEAP` (ver §8.4).
  - **Metas propostas em leitura (M-08):** heap livre mínimo ≥ 40 KB; maior bloco livre ≥ 16 KB.
  - **Medido** (ver tabela em §13).

- [ ] **8.3 Tempos.** Anote boot, abertura de livro, virada (último, p95, máximo) e a divisão
  `t_layout`, `t_desenho`, `t_envio`.
  - **Medido:** ver tabela em §13.

- [ ] **8.4 Copiar as linhas `HEAP` pelo monitor serial.**
  - O formato é `HEAP <id> free=<B> min=<B> big=<B> t=<ms>` (arquitetura §16.6). Ids: H0, H1, H2, H3, H4,
    H5@10, H5, H5-final e H6.
  - Pelo terminal do monitor, selecione as linhas que começam com `HEAP ` e copie para um arquivo de texto
    **fora do repositório**.
  - Redirecionar a saída do `device monitor` para arquivo **não foi verificado**. Se não funcionar, copie
    pela janela do terminal.
  - **Esperado:** as linhas H0 a H4 aparecem após o boot e a abertura de livro.

- [ ] **8.5 Teste de cores e de precisão.** Já cobertos em §1.2 e §2.3. Confirme que os botões estão no
  diagnóstico.

- [ ] **8.6 Energia no diagnóstico.** Confira: nível de backlight, estado da `PowerPolicy`, mV no ADC
  (GPIO35) e, se `bateria.instalada=1`, a tensão estimada e a %. Com `bateria.instalada=0` (padrão), o
  indicador de bateria fica oculto.
  - **Medido:** backlight ______ | estado ______ | mV no GPIO35 ______ | bateria instalada ______

---

## 9. Virada automática de 2.000 páginas

**Requisitos:** RF-11, M-09 (estabilidade em uso longo), M-02 (p95 de virada).

Parâmetros (arquitetura §16.7): N = 2.000 páginas, uma a cada 300 ms, no livro aberto. Ao chegar ao fim,
volta ao início.

- [ ] **9.1 Iniciar.** Abra `pt_conto_utf8.txt` (ou um livro com mais páginas, se houver) e ative a virada
  automática pelo diagnóstico.
  - **Esperado:** a virada começa e a contagem aparece.
  - **Medido:** iniciou (sim/não) ______

- [ ] **9.2 Sem reinício.** Deixe rodar até o fim das 2.000 páginas.
  - **Esperado:** **0 reinícios** (M-09). Confira o motivo do reset no boot seguinte e no diagnóstico.
  - **Medido:** reinícios ______ | duração total ______ min

- [ ] **9.3 Heap e maior bloco.** Compare o `H5@10` (virada 10) com o `H5-final`.
  - **Esperado:** heap livre e maior bloco livre caem **≤ 2 KB** em relação à virada 10 (M-09, meta proposta).
  - **Ponto de atenção:** a virada automática registra `H5@10` na 10ª virada (referência do M-09), `H5` a
    cada 100 viradas e `H5-final` ao terminar. Se o `H5@10` não aparecer no monitor, anote o primeiro `H5`
    disponível e registre a divergência.
  - **Medido:** virada 10 — free ______ / big ______ | H5-final — free ______ / big ______ | queda ______ KB

- [ ] **9.4 Tempos de virada.** Ao final, confira p95 e máximo.
  - **Esperado:** p95 ≤ 300 ms (meta proposta, M-02).
  - **Medido:** p95 ______ ms | máximo ______ ms | amostras ______

---

## 10. Energia

**Requisitos:** RF-48 (dormir e acordar), RF-41 (economia automática; parte prevista para a Fase 5), M-15,
M-16. **Perguntas:** P-07.

Valores padrão de `settings.txt` na Fase 1 (arquitetura §15): escurecer após 60 s, apagar após 120 s,
dormir automático **desligado** (`energia.dormir_s = 0`). Confira o padrão no diagnóstico ou no arquivo
`/.cyd/settings.txt` depois de o firmware criá-lo.

- [ ] **10.1 Escurecer por inatividade.** Deixe a tela ociosa por ~60 s, sem tocar.
  - **Esperado:** o backlight reduz. O primeiro toque acende a tela **sem virar a página**.
  - **Medido:** tempo até escurecer ______ s | o toque virou página (sim/não) ______

- [ ] **10.2 Apagar por inatividade.** Continue ocioso até ~120 s.
  - **Esperado:** a tela apaga (backlight 0, painel em sleep). Um toque acende de novo.
  - **Medido:** tempo até apagar ______ s | acendeu com o toque (sim/não) ______

- [ ] **10.3 Sem sono automático na Fase 1.** Deixe a placa ociosa por 10 min.
  - **Esperado:** a placa **não** entra em sono profundo sozinha (`energia.dormir_s = 0`).
  - **Medido:** entrou em sono (sim/não) ______

- [ ] **10.4 Dormir pelo menu (RF-48).** Abra um livro em uma página conhecida, toque no centro, escolha
  "Dormir".
  - **Esperado:** a posição é gravada, a tela apaga e a placa entra em sono profundo.
  - **Medido:** tela apagou (sim/não) ______ | página registrada ______

- [ ] **10.5 Acordar pelo toque (P-07).** Toque na tela. (Correção da 0.2.0: os pinos do SPI do toque ficam
  retidos no sono — CS alto, CLK/DIN baixos. Antes de dormir a serial mostra
  `SONO irq=1 toque_desperta=1 ext0=0 ext1=0`; `irq=0` ou `toque_desperta=0` ali explica um despertar que
  não acontece. Pela serial: `irq` antes, `sleep` para dormir, toque, e `irq` depois de acordar.)
  - **Esperado:** a placa acorda e reabre o mesmo livro na mesma página. O toque **não** vira página.
  - **Medido:** acordou pelo toque (sim/não) ______ | mesma página (sim/não) ______ | tempo até a página ______ s
    (meta proposta M-15 ≤ 3 s)

- [ ] **10.6 Acordar pelo BOOT (P-07).** Repita 10.4 e acorde pelo botão BOOT (GPIO0).
  - **Esperado:** acorda, reabre o mesmo livro na mesma página.
  - **Medido:** acordou pelo BOOT (sim/não) ______ | mesma página (sim/não) ______ | tempo ______ s

- [ ] **10.7 Ext0 e ext1 juntos (P-07).** Não há resposta pela documentação do ESP32 (ADR-0010). Teste:
  durma e acorde pelo toque; depois durma e acorde pelo BOOT; depois repita alternando.
  - **Esperado:** os dois despertares funcionam nos casos acima.
  - **Medido:** toque ok (sim/não) ______ | BOOT ok (sim/não) ______ | alternância ok (sim/não) ______

- [ ] **10.8 Corrente em sono profundo (P-07, M-16).** Meça a corrente com o multímetro em série com a
  alimentação, na faixa de mA (ou µA, se o multímetro tiver). Use a alimentação USB.
  - **Esperado (ADR-0010, interpretação):** faixa de mA, porque os reguladores e o CH340C seguem
    alimentados. O valor **não é uma meta** até ser medido (M-16).
  - **Medido:** ______ mA (ou µA) | método e faixa do multímetro ______

- [ ] **10.9 Consumo por estado (M-16).** Meça, com o mesmo método, em leitura com brilho padrão (80) e com a
  tela apagada. Registre cada valor.
  - **Medido:** leitura ______ mA | tela apagada ______ mA | sono profundo ______ mA

- [ ] **10.10 Gravação de posição antes do sono.** Após 10.4, religue a placa e abra o livro.
  - **Esperado:** mesma página (RF-08).
  - **Medido:** ok (sim/não) ______

---

## 11. Bateria

**Requisito:** RF-47 (indicador de bateria, parte prevista para a Fase 1 como leitura no diagnóstico),
RNF-19. **Pergunta:** P-12. **Guia de montagem:** `docs/hardware/bateria.md`.

Os passos deste item só valem **depois** da montagem da bateria, feita segundo `docs/hardware/bateria.md`,
com as conferências de multímetro antes da ligação.

- [ ] **11.1 Sem bateria.** Com `bateria.instalada = 0`, o indicador fica oculto no diagnóstico.
  - **Medido:** oculto (sim/não) ______

- [ ] **11.2 Ativar a bateria.** Com a bateria montada, mude `bateria.instalada=1` em `settings.txt` (ou o
  equivalente no firmware, conforme a implementação) e confira o diagnóstico.
  - **Esperado:** aparece o mV no GPIO35, a tensão estimada e a %.
  - **Medido:** mV ______ | tensão estimada ______ V | % ______

- [ ] **11.3 Comparação com o multímetro.** Meça a tensão da célula com o multímetro, na própria célula
  (após a chave). Compare com a tensão mostrada.
  - **Relação esperada:** o divisor 100 kΩ/100 kΩ divide por 2, então `V_célula ≈ 2 × mV_GPIO35`.
    `bateria.divisor_x1000` padrão = 2000 (razão 2,000).
  - **Meta proposta (RF-47):** diferença ≤ 50 mV depois da calibração.
  - **Medido:** V_célula (multímetro) ______ V | tensão exibida ______ V | diferença ______ mV

- [ ] **11.4 Calibração do divisor.** Se a diferença passar de 50 mV, ajuste `bateria.divisor_x1000` até
  bater, e registre o valor final.
  - **Medido:** valor ajustado ______

- [ ] **11.5 Aviso de bateria fraca e crítica.** A simulação de tensão crítica com fonte ajustável está
  prevista para a **Fase 5** (RF-47). Não faça na Fase 1. Registre "não aplicável nesta fase".

---

## 12. Perguntas de hardware em aberto

Estas perguntas do `docs/requisitos.md` §7.2 **dependem de teste na placa**. Feche cada uma com o resultado
e registre a conclusão na tabela.

| ID | Pergunta | Checagem | Resultado | Conclusão |
|---|---|---|---|---|
| **P-01** | Qual painel e orientação de toque a placa física tem? | §1.1 (ID do painel), §1.4 (alinhamento do toque) e §2.3 (precisão) | | |
| **P-07** | O despertar pelo toque (`ext0` no GPIO36) e pelo BOOT (`ext1` no GPIO0) funciona na placa, inclusive juntos? Quanto a placa consome dormindo? | §10.5 a §10.9 | | |
| **P-10** | Nomes de arquivo com acentos no FAT (nomes longos) funcionam com a biblioteca `SD` do core? | §4.4 e o nome de §0.2 | | |
| **P-12** | A ordem dos pinos do conector P3 (GPIO35/GND) e a ligação do VIN no CYD2USB são iguais às do esquemático do CYD original? | Multímetro, antes de montar a bateria. Ver `docs/hardware/bateria.md`, §5 (Conferências com multímetro) | | |

Pontos adicionais, do ADR-0003:

- [ ] **Ordem de inicialização SD × display.** O ADR-0003 registra um relato, **não verificado**, de que a
  ordem entre SD e display afeta a LovyanGFX. Se houver problema na inicialização, teste a ordem inversa e
  registre o resultado no ADR-0003.
  - **Medido:** problema observado (sim/não) ______

- [ ] **Frequência do SD (ADR-0003).** Comece em 20 MHz (`CYD_SD_FREQ_HZ`). Suba para 40 MHz só se o
  checklist passar. Registre o valor usado e os erros de leitura de §5 e §9.
  - **Medido:** frequência final ______ MHz | erros de leitura ______

---

## 13. Registro final

Preencha depois de executar os itens. A tabela de metas usa os valores dos itens acima.

| Meta | Descrição | Valor proposto | Medido | Atendida |
|---|---|---|---|---|
| M-01 | Boot até biblioteca (parcial na F1) | ≤ 3 s | | |
| M-02 | Virada p95 | ≤ 300 ms (desejável ≤ 200 ms) | | |
| M-04 | Feedback do toque | ≤ 100 ms | | |
| M-05 | Abrir TXT até 10 MB | ≤ 1,5 s | | |
| M-08 | Heap em leitura (TXT): mínimo / maior bloco | ≥ 40 KB / ≥ 16 KB | | |
| M-09 | 2.000 viradas: reinícios / queda | 0 / ≤ 2 KB | | |
| M-12 | Precisão do toque | ≥ 95% (19 de 20) | | |
| M-15 | Despertar do sono | ≤ 3 s | | |
| M-16 | Consumo por estado | medir e registrar | | (sem meta) |
| RF-01 | Cores e orientação | cores corretas | | |
| RF-03 | Sem cartão, sem loop | sem reinício | | |

Tabela de heap (copie as linhas `HEAP` do monitor):

| Id | Ponto | free (B) | min (B) | big (B) | t (ms) |
|---|---|---|---|---|---|
| H0 | início do `setup()` | | | | |
| H1 | display iniciado + faixas | | | | |
| H2 | toque + SD + configurações + fonte | | | | |
| H3 | biblioteca desenhada (fim do boot) | | | | |
| H4 | primeira página do livro | | | | |
| H5@10 (virada 10) | virada automática | | | | |
| H5-final | após 2.000 viradas | | | | |
| H6 | antes do sono profundo | | | | |

Tabela de tempos (diagnóstico, §8.3):

| Medida | Último | p95 | Máximo | Amostras |
|---|---|---|---|---|
| Boot | | — | | |
| Abertura de livro | | | | |
| Virada (total) | | | | |
| `t_layout` / `t_desenho` / `t_envio` | | | | |

**Conclusão da Fase 1 nesta placa:** ______________________________________________

**Data da execução:** ____/____/________ | **Versão do firmware:** ________ | **Painel:** ________

---

## 14. Desempenho: bancada serial e comparação A/B

**Issue #3.** **Meta:** virada de página p95 **< 200 ms**, instantânea (sem animação). Abrir o livro sem
"travar". Valores abaixo são metas e formato esperado; **nada aqui foi medido na placa ainda**.

### 14.1 Os dois firmwares

| Ambiente | O que faz | Para quê |
|---|---|---|
| `cyd2usb` | fonte de leitura inteira na RAM; página decodificada uma vez (cache) e as 8 faixas desenhadas do cache; abertura lê o começo do arquivo uma vez só; `last.txt` gravado depois da 1ª página e só se mudou | o firmware normal |
| `cyd2usb_legacy` | `-DCYD_PERF_LEGACY=1`: o caminho da fase 1 (glifos lidos do SD a cada caractere, linha relida do fluxo a cada faixa, abertura com leituras repetidas) | comparação A/B |

Os dois têm o OTA (§0.3.1) e o console serial. Compile e grave um de cada vez:

```
python -m platformio run -e cyd2usb_legacy
python tools/ota/serial_ota.py --port COM5 flash .pio/build/cyd2usb_legacy/firmware.bin
python -m platformio run -e cyd2usb
python tools/ota/serial_ota.py --port COM5 flash .pio/build/cyd2usb/firmware.bin
```

### 14.2 Rodar a bancada

Abra o monitor e digite os comandos (terminados em Enter):

```
python -m platformio device monitor -b 115200
```

| Comando | Efeito |
|---|---|
| `help` | lista os comandos |
| `heap` | sondas H0–H6 e o heap agora, com `font=ram\|sd` e o tamanho da fonte na RAM |
| `irq` | nível do GPIO36 (PENIRQ do toque: 1 = solto, 0 = tocando) e se há toque |
| `sleep` | o mesmo que "Dormir" no menu (sono profundo; acorda pelo toque ou pelo BOOT) |
| `bench <caminho> <n> [deslocamento]` | abre o livro no deslocamento (padrão 0 = início, igual nos dois firmwares) e vira `n` páginas para a frente |
| `benchb <caminho> <n> [deslocamento]` | idem e depois volta `n` páginas |

O caminho pode ter espaços (ou vir entre aspas): `bench /books/Machado de Assis/Dom Casmurro.txt 50`.
Sem o monitor, pelo script: `python tools/ota/serial_ota.py --port COM5 cmd "bench /books/Machado de Assis/Dom Casmurro.txt 50" --wait 60`.

- `n` até 65.535. Os percentis (`*_ms` = p50, `*_p95`, `turn_*`) cobrem **todas** as `n` viradas:
  histograma com baldes de 1 ms para a virada inteira (até 511 ms) e de 0,5 ms para as fases (até 64 ms),
  arredondado para cima no balde e nunca acima do máximo; acima do último balde vale o máximo exato
  (`turn_max` é sempre exato).
- Qualquer linha recebida na serial conta como atividade (acende a tela e adia o sono), para a sessão de
  bancada/OTA não ser cortada pelo sono profundo.
- O `cyd2usb_legacy` também volta ao ritmo de toque da fase 1 (laço de 10 ms com o dedo na tela, soltura
  confirmada em ~10-20 ms); o `cyd2usb` consulta a cada 2 ms. Nos dois, a soltura é confirmada após 10 ms
  e duas viradas por toque ficam a pelo menos 120 ms (contra a virada dupla por repique).
- A bancada **não grava nada do estado de leitura**: nem `progress.txt`, nem `last.txt`. O livro que
  estava aberto tem o progresso pendente gravado ao começar (como ao sair dele) e, no fim, a bancada
  volta à tela e ao livro anteriores, na mesma posição (`BENCH fim restaurado=sim`). Gravações que
  continuam: o `meta.txt` na 1ª abertura de um livro (cache da codificação detectada) e a guarda de boot
  na NVS enquanto o livro da bancada está aberto (proteção contra travamento, apagada ao fechar).
  Toques durante a bancada são ignorados.
- Rode cada comando **duas vezes** e anote a segunda: a 1ª abertura de um livro grava o `meta.txt`
  (`detect_ms` > 0).

### 14.3 Saída esperada (formato)

```
BENCH inicio caminho="/books/Machado de Assis/Dom Casmurro.txt" n=50 deslocamento=0
BENCHOPEN wall_ms=.. total_ms=.. id_ms=.. prog_ms=.. detect_ms=.. guard_ms=.. layout_ms=.. text_ms=.. draw_ms=.. send_ms=.. last_ms=..
BENCH open_ms=.. layout_ms=.. draw_ms=.. send_ms=.. turn_p50=.. turn_p95=.. turn_max=.. heap_free=.. heap_big=.. layout_p95=.. text_p95=.. draw_p95=.. send_p95=.. text_ms=.. n=50 mode=cache font=ram font_ram=67777
BENCHB ...   (só no benchb: as viradas para trás)
```

- Tempos em ms com uma casa. Na linha `BENCH`, `layout_ms`/`draw_ms`/`send_ms`/`text_ms` são medianas por
  virada; `*_p95` são os p95 de cada fase; `turn_*` é a virada inteira (layout + cache + desenho + envio),
  medida sem o toque.
- `BENCHOPEN`: `id_ms` (abrir o arquivo + começo + BookId), `prog_ms` (progress/meta), `detect_ms` (só na
  1ª abertura), `guard_ms` (NVS), `layout_ms` (posicionar e paginar), `text_ms`/`draw_ms`/`send_ms` (1ª
  página), `last_ms` (last.txt, depois da página aparecer), `total_ms` (abertura inteira), `wall_ms`
  (inclui o aviso "Abrindo…").
- `mode=legado font=sd` identifica o firmware `cyd2usb_legacy`. No `cyd2usb`, `font=sd` significa que não
  houve bloco contíguo para a fonte (aviso no log `fonte: sem bloco...`): registre como falha.

### 14.4 Registro

- [ ] **14.4.1 Virada.** `benchb <livro> 50` nos dois firmwares.
  - **Esperado (cyd2usb):** `turn_p95` < 200 ms; `heap_big` ≥ 16 KB (M-08).
  - **Medido legado:** turn_p50 ____ | turn_p95 ____ | draw_p95 ____ | send_p95 ____
  - **Medido cyd2usb:** turn_p50 ____ | turn_p95 ____ | draw_p95 ____ | send_p95 ____ | heap_free ____ | heap_big ____
- [ ] **14.4.2 Abertura.** Segunda execução de `bench <livro> 1` nos dois firmwares.
  - **Medido legado:** total ____ | id ____ | prog ____ | layout ____ | draw ____ | last ____
  - **Medido cyd2usb:** total ____ | id ____ | prog ____ | layout ____ | draw ____ | last ____
- [ ] **14.4.3 Toque real.** No `cyd2usb`, vire 50 páginas com o dedo e veja "Tempos" no diagnóstico (§8).
  - **Esperado:** p95 da virada < 200 ms (o tempo conta do 1º instante em que o dedo sai da tela; a soltura
    é confirmada após 10 ms).
- [ ] **14.4.4 Sem virada dupla.** No `cyd2usb`, 50 toques rápidos e firmes na zona "próxima": cada toque
  vira **uma** página (conte as páginas pelo percentual). Repita com toques bem leves e com o dedo
  arrastando ao soltar.
  - **Medido:** toques ____ | páginas viradas ____
  - **Medido:** p95 ____ ms | máximo ____ ms

