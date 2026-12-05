# Roadmap — cyd-ereader

Leitor de e-books para o CYD ESP32-2432S028 (versão com duas portas USB). Cada fase só termina quando
seus critérios de aceite passam **na placa real**. Os detalhes estão em [`requisitos.md`](requisitos.md),
[`arquitetura.md`](arquitetura.md) e [`adr/`](adr/).

| Fase | Entrega | Status |
|---|---|---|
| 1 | Arquitetura + fundação: TXT lido do microSD | em andamento |
| 2 | Leitor de EPUB | planejada |
| 3 | Wi-Fi + catálogos OPDS | planejada |
| 4 | Conversor no PC | planejada |
| 5 | Refinamento da experiência e energia | planejada |
| 6 | Entrega 1.0 | planejada |

## Fase 1 — Arquitetura + fundação

Requisitos, arquitetura, ADRs e um firmware mínimo.

**Aceite:**
- Na placa, a tela de teste mostra as cores corretas em retrato.
- O toque calibrado acerta ≥ 95% dos alvos de 40×40 px.
- Sem cartão, aparece "Insira o cartão microSD" com nova tentativa, sem reinício.
- A biblioteca mostra os TXT de `/books` e as subpastas como coleções.
- Um TXT em português, em UTF-8 **ou CP1252**, abre com acentos corretos, vira página por toque, e
  avançar 10 + voltar 10 volta à mesma linha.
- Depois de desligar e religar, o livro retoma na mesma página.
- O diagnóstico mostra versão, painel, heap (livre, mínimo, maior bloco) e tempos.
- A virada automática de 2.000 páginas termina sem reinício.
- "Dormir" apaga o aparelho, e um toque (ou o BOOT) o acorda na mesma página.
- `pio test -e native` passa.

## Fase 2 — Leitor de EPUB

Abrir EPUB 2/3 sem DRM direto do microSD, com tipografia boa e sem estourar a memória.

**Aceite:**
- 10 EPUBs reais do Project Gutenberg em português abrem, mostram o sumário e paginam com justificação e
  hifenização.
- A posição é retomada depois de reiniciar e depois de apagar o cache.
- A biblioteca mostra título, autor e **miniatura da capa**.
- Um corpus de 20 EPUBs malformados não causa nenhum reinício.
- A segunda abertura de um capítulo fica dentro da meta de tempo.

## Fase 3 — Wi-Fi + catálogos OPDS

Navegar em catálogos públicos e baixar livros pelo próprio aparelho.

**Aceite:**
- Conectar a uma rede WPA2, navegar até "Gutenberg — português", buscar e baixar um EPUB.
- O livro aparece na coleção "Downloads" e abre.
- Cancelar um download não deixa arquivo parcial.
- Erros de rede mostram mensagens claras, sem reinício.
- Um servidor calibre local funciona por HTTP.

## Fase 4 — Conversor no PC

Ferramenta de linha de comando, em Python, que prepara livros em lote.

**Aceite:**
- Uma pasta com 30 livros mistos (EPUB/TXT, com subpastas) é processada num único comando.
- Os livros convertidos aparecem no aparelho e abrem.
- Um TXT em CP1252 fica correto.
- Rodar duas vezes não duplica livros.
- O relatório lista os livros convertidos, ignorados e com erro.

## Fase 5 — Refinamento da experiência e energia

Leitura no nível "perto de um Kindle" e uso portátil com bateria de lítio.

**Aceite:**
- Pelo menos 2 fontes e 4 tamanhos, com repaginação que mantém o trecho.
- Margens, entrelinha, temas claro/sépia/escuro e brilho manual e automático.
- Barra de status com percentual, capítulo e relógio.
- Marcadores e biblioteca com ordenação e "Continuar lendo".
- Escurecer, apagar e dormir automaticamente por inatividade.
- Indicador de bateria com aviso de bateria fraca.
- Consumo e autonomia medidos e documentados.
- Todas as metas de desempenho atingidas na placa.

## Fase 6 — Entrega 1.0

Produto estável e fácil de instalar.

**Aceite:**
- Release `v1.0.0` com binário.
- Gravação sem PlatformIO.
- Manual em PT-BR, incluindo a montagem da bateria.
- Tela "Sobre" com licenças.
- Alguém sem ambiente de desenvolvimento grava o firmware, prepara o microSD e lê um livro seguindo só a
  documentação.

**Fora do escopo da 1.0:**
- livros com DRM;
- imagens dentro do texto;
- OPDS com login;
- OPDS 2.0;
- PDF/MOBI;
- Bluetooth e áudio.
