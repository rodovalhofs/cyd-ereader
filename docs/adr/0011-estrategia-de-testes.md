# ADR-0011 — Estratégia de testes: lógica pura em `lib/` testada no PC com Unity e checklist na placa

**Status:** Aceita (05/12/2026).

## Contexto

- O PlatformIO roda testes Unity no host (`native`) e em placas [F67][F68]. O `test_build_src` vem como
  `no` por padrão [F69].
- No Windows, a plataforma `native` não instala compilador: é preciso ter o MSYS2 no PATH [F66]. Nesta
  máquina existe `C:\msys64\mingw64\bin\g++.exe` (GCC 16.2.0, MSYS2, verificado em 05/12/2026).
- O RNF-13 pede que UTF-8, quebra de linha, hifenização, paginação e parsers sejam testáveis sem
  hardware.

## Decisão

1. **Regra de dependência que torna o teste possível:** todo módulo de `lib/` é C++17 puro. Ele **não
   inclui** `Arduino.h`, LovyanGFX nem headers `esp_*`/`freertos`. O próprio `env:native` impõe a regra,
   porque um include proibido quebra o build. O hardware entra por adaptadores em `src/hal/`, que
   implementam as interfaces de `lib/`.
2. **Interfaces nas costuras (seams) com dois adaptadores reais:**

   | Interface | Adaptador na placa | Adaptador nos testes |
   |---|---|---|
   | `store::FileSystem` / `store::File` | `SdFileSystem` (SD/FatFs) | `MemFileSystem` (em memória, com injeção de falhas) |
   | `font::FontMetrics` | `VlwMetrics` sobre o VLW no SD | `VlwMetrics` sobre o mesmo VLW de `test/fixtures/`, ou `FixedMetrics` |
   | `layout::Hyphenator` | `LiangHyphenator` (F2) / `NoHyphenation` | os mesmos |
   | relógio (`uint32_t nowMs` passado como argumento) | `millis()` em `src/` | valor controlado no teste |

   Não existe *seam* hipotética. O renderizador e os drivers ficam em `src/` e são cobertos pelo
   checklist.
3. **Ambientes:** `[env:native]` com `platform = native @ 1.2.1`, `test_framework = unity` e
   `-std=c++17`, compilando só `lib/` + `test/`. `[env:cyd2usb]` compila tudo.
4. **Script `tools/test-native.ps1`:** põe `C:\msys64\mingw64\bin` à frente no PATH da sessão e roda
   `pio test -e native`. Uso no dia a dia: `pwsh tools/test-native.ps1`.
5. **Testes primeiro (TDD)** para `text`, `flow`, `layout`, `reader`, `store`, `library` e `power`.
   Testes *golden* de layout usam a fonte VLW real e TXT de fixture, comparando os inícios de linha e de
   página com valores conhecidos.
6. **Na placa:** checklist manual em `docs/teste-hardware.md` + tela de diagnóstico (RF-11) com sondas de
   heap e tempos, e virada automática de 2.000 páginas (M-09). Não haverá testes Unity rodando na placa na
   Fase 1. Reavaliar na Fase 2 para ZIP e inflate com arquivos reais no SD.
7. **Corpus versionado** em `test/fixtures/`: TXT de caracteres (RNF-11), CP1252, misto, sem quebras,
   estilo Gutenberg e vazio. Os EPUBs e malformados chegam na Fase 2.

## Alternativas consideradas

- **GoogleTest/Doctest.** Melhores asserções, mas o Unity é o padrão do PlatformIO [F68] e roda igual
  na placa, se preciso.
- **Só testes na placa.** Ciclo lento (gravar, rodar, ler a serial) e sem cobertura dos casos de borda.
- **Mockar a LovyanGFX para testar telas.** Custo alto e pouco valor: as telas são finas e o
  comportamento fica nos módulos puros.

## Consequências

- O `lib/` não pode usar `String` do Arduino nem `Serial`. Para logar, os módulos devolvem `Status` e
  quem loga é o `src/`.
- Os módulos puros evitam alocação dinâmica no caminho de virada de página: buffers são passados pelo
  chamador ou alocados uma vez. Isso também reduz a fragmentação (M-09).
- Se um include proibido quebrar o build `native`, isso é tratado como erro de arquitetura, não do
  teste.
