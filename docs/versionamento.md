# Versionamento

O firmware do cyd-ereader segue o **versionamento semântico** (MAJOR.MINOR.PATCH). Este documento fixa a
política, o que conta como mudança incompatível neste projeto, o mapa de fases para versões, as tags e
onde a versão fica.

## Fontes

- Wikipedia, "Software versioning", seção "Semantic versioning":
  <https://en.wikipedia.org/wiki/Software_versioning#Semantic_versioning>
- Semantic Versioning 2.0.0 (especificação à qual a Wikipedia remete para as regras finas):
  <https://semver.org/spec/v2.0.0.html>

Nas seções a seguir, **(W)** marca o que vem da Wikipedia, **(S§n)** o item *n* da especificação SemVer
2.0.0 e **(P)** uma decisão deste projeto.

## Regras gerais

1. **Formato.** A versão tem três números, MAJOR.MINOR.PATCH (W). Cada um é um inteiro não negativo, sem
   zeros à esquerda (S§2). Exemplos válidos: `0.2.0` e `1.0.0`. `01.2.0` e `1.2` são inválidos.
2. **O que incrementar** (W; S§6–8):
   - **MAJOR** para mudança incompatível (*breaking*);
   - **MINOR** para funcionalidade nova compatível;
   - **PATCH** para as demais mudanças compatíveis (correções).
3. **Zerar os componentes menores.** Subir MINOR zera o PATCH, e subir MAJOR zera MINOR e PATCH (S§7,
   S§8). Exemplo: `0.2.3` → `0.3.0`, e `0.9.1` → `1.0.0`.
4. **Versões abaixo de 1.0.0** indicam desenvolvimento inicial: o produto está incompleto e mudanças
   incompatíveis são comuns (W). Pela especificação, qualquer coisa pode mudar a qualquer momento e a
   interface pública não deve ser considerada estável (S§4).
5. **A 1.0.0** é o marco em que todas as funcionalidades principais existem e o produto é confiável
   para uso geral (W). É ela que define a interface pública (S§5).
6. **Pré-lançamento.** Um sufixo com hífen marca uma versão de pré-lançamento, de menor precedência que
   a final, na ordem alpha < beta < rc < final (W). Exemplo: `1.0.0-rc.1` < `1.0.0`. Pela especificação,
   os identificadores são separados por ponto e comparados um a um: os numéricos como números e os
   alfanuméricos em ordem ASCII (S§9, S§11). Assim, `1.0.0-rc.2` < `1.0.0-rc.10`.
7. **Metadados de build** vêm depois de `+`, por exemplo `0.2.0+g1a2b3c4`. Eles **não** afetam a
   precedência: `0.2.0+gaaaaaaa` e `0.2.0+gbbbbbbb` são a mesma versão (S§10).
8. **Uma versão publicada não muda.** Qualquer alteração, por menor que seja, sai numa versão nova (S§3).

## O que é "incompatível" neste firmware (P)

A interface pública do firmware é tudo aquilo de que dependem o cartão do usuário, as ferramentas do PC e
a placa já gravada. Mesmo em 0.x, uma mudança que quebre algum item abaixo é tratada como incompatível:
precisa estar registrada no CHANGELOG (seção "Alterado", com a palavra **INCOMPATÍVEL**) e ter um caminho
de migração ou um aviso.

| Superfície | Exemplos de mudança incompatível |
|---|---|
| Layout do microSD e formatos em `/.cyd/` | mudar o formato de `progress.txt`, `meta.txt`, `last.txt`, `settings.txt` ou do índice; mudar o cálculo do BookId (o progresso salvo se perde); subir a versão em `/.cyd/VERSION` |
| Chaves de configuração | renomear ou remover uma chave de `settings.txt`, ou mudar a unidade de uma chave |
| Protocolo serial (OTA e console) | mudar `PING`/`PONG`, `OTA <bytes> <md5>`/`OTA READY`/`OTA ACK`/`OTA OK`, `REBOOT`, ou o formato das linhas `BENCH*` que o `tools/ota/serial_ota.py` ou scripts de medição leem. Acrescentar um campo no fim de uma linha não quebra nada |
| Tabela de partições | qualquer mudança em `board_build.partitions`. **Não dá para aplicar por OTA**: exige gravar pela USB (`-t upload`), e isso precisa estar avisado no CHANGELOG |
| NVS | mudar a chave ou o formato da calibração do toque, da guarda de boot ou do perfil de painel |

Enquanto o projeto está em 0.x, o número que sobe por entrega é o MINOR, mesmo quando ela tem uma mudança
incompatível. A regra 4 permite isso, e o mapa abaixo já reserva um MINOR por fase.

## Mapa de fases para versões (P)

| Entrega | Versão |
|---|---|
| Fase 1: arquitetura e fundação | 0.1.0 |
| Fase 2a: desempenho (issue #3) | 0.2.0 |
| Fase 2b | 0.3.0 |
| Fase 2c | 0.4.0 |
| Fase 3: Wi-Fi e OPDS | 0.5.0 |
| Fase 4: conversor no PC | 0.6.0 |
| Fase 5: refinamento e energia | 0.7.0 |
| Fase 6: entrega 1.0 | `1.0.0-rc.1`, `1.0.0-rc.2` … → `1.0.0` |

- Uma entrega que só corrige defeitos sobe o **PATCH**. Exemplo: `0.2.0` → `0.2.1`.
- Depois da 1.0.0, valem as regras gerais sem a folga do 0.x: incompatível sobe o MAJOR.

## Tags no git (P)

- Cada versão lançada recebe uma **tag anotada** `vX.Y.Z` no **commit de merge em `main`**:

  ```
  git tag -a v0.2.0 -m "cyd-ereader 0.2.0 — fase 2a (desempenho)"
  git push origin v0.2.0
  ```

- Builds para teste na placa antes do lançamento podem receber tags de pré-lançamento `vX.Y.Z-rc.N`
  (por exemplo `v0.2.0-rc.1`) no commit testado, quando for útil rastrear o que foi medido.
- Uma tag não é movida nem reaproveitada (regra 8). Se a versão lançada tiver erro, a correção sai como
  PATCH.

## Onde a versão fica (fonte única)

- **`platformio.ini`, seção `[cyd]`, chave `version`.** É o único lugar editado à mão.
- O `build_flags` gera `CYD_FW_VERSION` (SemVer puro, por exemplo `"0.2.0"`) a partir de `${cyd.version}`.
- O `tools/version.py` (extra_script `pre:` do ambiente `cyd2usb`, herdado pelo `cyd2usb_legacy`) faz
  duas coisas:
  1. valida a versão com a expressão regular oficial do SemVer 2.0.0 e **falha o build** se ela for
     inválida;
  2. gera `cyd_build_info.h` no diretório de build com `CYD_FW_BUILD` = versão + metadados de build:
     `+g<hash curto do git>` e `.dirty` se houver mudanças não commitadas (inclusive arquivos novos não
     ignorados). Exemplo: `0.2.0+g1a2b3c4.dirty`. Sem git, `CYD_FW_BUILD` = `CYD_FW_VERSION`.
- O código inclui `include/fw_version.h`, que expõe as duas macros.
- **Onde aparece:** na linha de boot da serial (`cyd-ereader 0.2.0+g1a2b3c4 reset=...`), na resposta do
  `PING` (`PONG cyd-ereader 0.2.0+g1a2b3c4`) e na página "Sistema" do diagnóstico. O splash mostra só a
  versão (`CYD_FW_VERSION`).
- As versões em `lib/*/library.json` são metadados internos do gerenciador de bibliotecas do PlatformIO.
  Elas **não** são a versão do firmware.

## Ao lançar uma versão (P)

1. No branch da entrega, ajuste `[cyd] version` e, no `CHANGELOG.md`, dê à entrada `[X.Y.Z]` a data do
   merge (dd/mm/aaaa). Enquanto a entrega não é lançada, a entrada fica marcada como versão atual do
   branch, sem data.
2. Faça o merge em `main`.
3. Crie a tag anotada `vX.Y.Z` no commit de merge e envie a tag.
