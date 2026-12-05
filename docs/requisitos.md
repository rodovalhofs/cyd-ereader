# Requisitos — cyd-ereader

> Versão 0.2, de 05/12/2026. Cobre o produto inteiro (Fases 1 a 6). Cada requisito traz a fase em que
> deve ficar pronto.
> **Mudanças da 0.2:** o usuário respondeu às perguntas P-04, P-05, P-06 e P-08, e os ADRs fecharam as
> P-02, P-03 e P-11 (ver §7.3). Isso alterou os RF-04, RF-05, RF-11, RF-14, RF-19, RF-25, RF-30 e RF-41
> e o RNF-09, e criou os RF-47, RF-48, RNF-19, M-15 e M-16.
> Base: plano do projeto e pesquisa técnica em [`docs/pesquisa/fase1-pesquisa-tecnica.md`](pesquisa/fase1-pesquisa-tecnica.md).
> As referências `[Fn]` apontam para as fontes listadas nessa pesquisa.
> Este documento diz **o que** o produto faz e com que qualidade. **Como** fazer (módulos, bibliotecas,
> formatos) fica em `docs/arquitetura.md` e nos ADRs.

Convenções:
- **Fase** indica quando o requisito precisa estar pronto e aceito. Um requisito de fase anterior continua
  valendo nas seguintes.
- **(norma)** indica fato tirado de fonte; **(interpretação)** indica leitura técnica; **(suposição)**
  indica premissa ainda não verificada.
- Os números da seção 5 são **metas propostas**, não medições.

---

## 1. Problema e visão

**Problema.** Ler livros numa tela pequena e barata costuma ser ruim: acentos quebrados, página que demora
a virar, livro que perde a posição, EPUB que trava o aparelho. A placa CYD (ESP32-2432S028, versão com duas
portas USB) tem tela, toque, microSD e Wi-Fi. Por outro lado, tem só ~320 KB de RAM e nenhuma PSRAM. Não
existe leitor livre, compatível com GPL-3.0, que faça bem EPUB + OPDS nessa placa. O único projeto
encontrado para ela usa licença não comercial (PolyForm NC) e não pode ser reaproveitado [F12].

**Visão.** Um leitor de bolso que, para o uso de uma pessoa, fique **perto de um Kindle**:
- liga e volta à página onde parou;
- vira a página sem atraso perceptível;
- mostra texto em português com tipografia correta (acentos, justificação, hifenização);
- abre EPUB e TXT direto do microSD;
- baixa livros de domínio público por Wi-Fi, num catálogo OPDS, sem precisar de PC;
- tem um conversor no PC para preparar vários livros de uma vez.

**Prioridade em caso de conflito:** qualidade e estabilidade da leitura > velocidade > recursos novos.

## 2. Persona e uso

**Usuário único:** o próprio desenvolvedor, hobbista, brasileiro. Lê sobretudo prosa (romance, contos,
ensaios) em português e às vezes em inglês. Usa Windows 11. Monta e grava o firmware ele mesmo.

Cenários principais:
1. Ligo o aparelho e continuo o livro de onde parei, sem navegar por menus.
2. Viro páginas com um toque na lateral durante sessões de 30 a 60 minutos, sem travamentos.
3. Copio EPUBs e TXTs para o microSD (direto ou pelo conversor) e eles aparecem na biblioteca com
   título e autor.
4. Abro o sumário e pulo para um capítulo.
5. Conecto ao Wi-Fi de casa, navego no Project Gutenberg filtrando português, baixo um livro e começo a ler.
6. Aponto o conversor para uma pasta com dezenas de livros e recebo um relatório do que foi gravado e do
   que falhou.
7. À noite, uso tema escuro e brilho baixo; o aparelho apaga sozinho se eu dormir lendo.
8. Abro um EPUB defeituoso: o aparelho mostra uma mensagem e volta à biblioteca, sem reiniciar.

Alimentação: **portátil, com bateria de lítio** (decisão do usuário de 05/12/2026, P-08). A USB continua
servindo para gravar o firmware e para depurar. A placa não tem carregador nem entrada de bateria. O
hardware externo (carregador com proteção, chave, boost de 5 V no VIN, divisor no GPIO35) está no
ADR-0010. Economizar energia é prioridade.

---

## 3. Requisitos funcionais

Formato: **ID — requisito.** *Aceite:* como verificar.

### 3.1 Fase 1 — Fundação (tela, toque, microSD, TXT)

- **RF-01 — Inicialização da tela.** Orientação retrato (240×320), cores corretas. O perfil de painel
  (ST7789 do CYD2USB ou ILI9341) é escolhido num único ponto de configuração ou detectado
  automaticamente. *Aceite:* na placa real, uma tela de teste mostra vermelho, verde, azul, branco e preto
  com as cores certas e o texto na orientação correta.
- **RF-02 — Toque calibrado.** Rotina de calibração guiada, com valores salvos e reaproveitados no
  próximo boot. A recalibração fica acessível por um gesto no boot ou por um menu. *Aceite:* depois de
  calibrar, 19 de 20 toques em alvos de 40×40 px espalhados pela tela acertam o alvo (meta M-12).
- **RF-03 — microSD.** Monta o cartão FAT32 no boot. Sem cartão, ou com cartão ilegível, mostra
  "Insira o cartão microSD" e o botão "Tentar de novo", sem entrar em loop de reinicialização.
  *Aceite:* ligar sem cartão, inserir o cartão e tocar em "Tentar de novo" leva à biblioteca.
- **RF-04 — Biblioteca básica com coleções.** Lista os livros de `/books` (`.txt` na Fase 1; `.epub` a
  partir da Fase 2). **Cada subpasta de `/books` aparece como uma coleção** (P-06), com até 4 níveis. Ao
  tocar numa coleção, o aparelho entra nela, e um botão volta ao nível anterior. Mostra primeiro as
  coleções, depois os livros, em ordem alfabética pt-BR (sem diferenciar acentos nem caixa), com
  rolagem por páginas e nomes acentuados corretos. Arquivos e pastas que começam com `.` ficam ocultos.
  *Aceite:* 50 arquivos com nomes acentuados, distribuídos entre a raiz e 2 coleções (uma delas com
  subcoleção), aparecem todos, no lugar e na ordem certos.
- **RF-05 — Abrir TXT (UTF-8 ou CP1252).** Ignora o BOM, preserva quebras de parágrafo (TXT com quebra
  fixa de linha e parágrafo por linha em branco, ou uma linha por parágrafo; detecção automática) e
  exibe todo o conjunto de caracteres do RNF-11.
  - **No aparelho:** detecta TXT que não é UTF-8 e o lê como **CP1252**, transcodificando na leitura.
    Isso também cobre o ISO-8859-1 nos caracteres imprimíveis (P-05; regras no ADR-0005).
  - Uma sequência UTF-8 inválida num arquivo UTF-8 vira um caractere substituto, sem travar.

  *Aceite:* arquivo UTF-8 de teste com todos os caracteres do conjunto e algumas sequências inválidas é
  exibido corretamente; o mesmo texto salvo em CP1252 aparece com acentos corretos.
- **RF-06 — Paginação de TXT.** Quebra de linha entre palavras; só corta uma palavra se ela for maior
  que a linha. Nenhuma linha passa da margem. *Aceite:* inspeção visual de 20 páginas e teste nativo
  da quebra de linha.
- **RF-07 — Virar página por toque.** Toque na zona direita avança; toque na zona esquerda volta.
  Voltar exibe exatamente a página anterior. *Aceite:* avançar 10 páginas e voltar 10 retorna à mesma
  primeira linha.
- **RF-08 — Salvar e retomar posição.** A posição de cada livro é gravada no microSD até 3 s depois de
  virar a página e ao sair do livro. *Aceite:* desligar da tomada 5 s ou mais depois de uma virada de
  página e religar; ao reabrir o livro, a mesma página aparece.
- **RF-09 — Sair do livro.** Um toque no centro abre um menu mínimo com "Voltar à biblioteca".
  *Aceite:* ida e volta entre leitura e biblioteca sem perder a posição.
- **RF-10 — Indicador de progresso mínimo.** Percentual lido no rodapé da página (no TXT, posição em
  bytes ÷ tamanho do arquivo). *Aceite:* 0% na primeira página e 100% na última.
- **RF-11 — Diagnóstico.** Tela ou log serial com: versão do firmware, painel detectado, heap livre,
  heap livre mínimo, maior bloco livre e tempos medidos (boot, virada de página, abertura), além da
  tensão lida no GPIO35 quando a bateria estiver instalada (RF-47). Inclui um modo de **virada
  automática** de N páginas para teste de longa duração. *Aceite:* os valores aparecem e permitem
  conferir as metas da seção 5.
- **RF-12 — Erros sem reinício.** Toda falha prevista (arquivo ausente, arquivo vazio, falha de leitura
  do SD) gera uma mensagem curta em PT-BR e um caminho de volta. *Aceite:* abrir arquivo de 0 byte e
  remover o cartão durante a leitura não reiniciam o aparelho.
- **RF-48 — Dormir e acordar.** O menu de leitura tem "Dormir": o aparelho grava a posição, apaga a tela
  e entra em sono profundo. Um toque na tela (ou o botão BOOT) o acorda e reabre o mesmo livro na mesma
  página. A tela também escurece e apaga por inatividade, com tempos configuráveis, e o primeiro toque só
  acende a tela, sem virar página. Fonte de despertar: decisão provisória no ADR-0010, a validar no
  hardware (P-07). *Aceite:* dormir, acordar pelo toque e ver a mesma página; repetir pelo BOOT; deixar
  ocioso e ver a tela escurecer e apagar.

### 3.2 Fase 2 — Leitor de EPUB

- **RF-13 — Abrir EPUB 2 e EPUB 3 sem DRM.** Lê `container.xml`, o OPF (metadados e spine) e os
  capítulos XHTML do microSD. *Aceite:* corpus de 10 EPUBs reais do Project Gutenberg em português
  (variantes `epub.noimages` e `epub3.images`) abre sem erro.
- **RF-14 — Formatação suportada.** Parágrafos, títulos `h1`–`h6`, negrito, itálico, `br`, `hr`,
  listas simples, `blockquote` (recuo) e entidades HTML (nomeadas e numéricas). Tags desconhecidas não
  são desenhadas, mas o texto delas aparece; `script` e `style` são descartados; tabelas viram texto
  linear. **Imagens no texto não são exibidas na 1.0** (P-04): viram o marcador "[imagem]" ou "[imagem:
  texto alternativo]". A exibição de imagens fica para depois da 1.0. *Aceite:* EPUB de teste com cada
  elemento exibe o resultado esperado.
- **RF-15 — Layout tipográfico.** Texto justificado, com hifenização em português e respeito ao hífen
  suave (U+00AD). O mínimo é de 2 letras antes e 3 depois do hífen, como nos padrões `hyph-pt` [F37].
  *Aceite:* um teste nativo com uma lista de palavras de referência acerta as quebras; inspeção visual
  mostra justificação sem "rios" grosseiros.
- **RF-16 — Cache de paginação.** O resultado da paginação é guardado no microSD. O cache é invalidado
  quando mudam fonte, tamanho, margens, espaçamento ou versão do formato de cache. Cache corrompido ou
  apagado é regenerado sem erro. *Aceite:* a segunda abertura cumpre a meta M-07; corromper o arquivo
  de cache não reinicia o aparelho.
- **RF-17 — Sumário.** Exibe o índice (NCX no EPUB 2, `nav` no EPUB 3) e pula para o capítulo
  escolhido. Sem índice, lista os itens do spine. *Aceite:* em 5 livros do corpus, o sumário abre e
  cada entrada testada leva ao início do capítulo certo.
- **RF-18 — Posição estável no EPUB.** A posição é guardada como capítulo + deslocamento no texto,
  e não como número de página, para sobreviver à repaginação. O percentual é estimado pelo tamanho dos
  capítulos, sem paginar o livro inteiro. *Aceite:* retomar após reinício volta à mesma página; após
  apagar o cache, volta à página que contém o mesmo trecho.
- **RF-19 — Metadados e capa na biblioteca.** Título e autor do OPF aparecem no lugar do nome do
  arquivo. Se faltarem, usa o nome do arquivo. **A miniatura da capa é obrigatória na 1.0** (P-04): é
  gerada uma vez, na indexação, e guardada no microSD. Capa ausente ou em formato não suportado (PNG,
  JPEG progressivo) gera uma capa sintética com título e autor (ADR-0006). *Aceite:* os 10 livros do
  corpus aparecem com título, autor e capa.
- **RF-20 — EPUB inválido ou protegido.** EPUB com DRM (presença de `META-INF/encryption.xml` com
  conteúdo cifrado) mostra "Livro protegido por DRM — não suportado". EPUB malformado mostra "Não foi
  possível abrir este livro" e volta à biblioteca. *Aceite:* corpus de casos malformados do RNF-06 com
  zero reinícios (meta M-11).

### 3.3 Fase 3 — Wi-Fi e catálogos OPDS

- **RF-21 — Configurar Wi-Fi.** Busca redes de 2,4 GHz, permite escolher uma, digitar a senha em
  teclado na tela (com opção "mostrar senha") e salva até 3 redes. Conecta automaticamente só quando
  o usuário entra na área de rede. *Aceite:* conectar a uma rede WPA2 com senha de 16 caracteres
  (letras, números e símbolos) e reconectar depois de reiniciar, sem digitar de novo.
- **RF-22 — Lista de catálogos.** Lista editável num arquivo de texto no microSD (nome + URL), aceitando
  HTTPS e HTTP (este para servidor local, como o calibre [F59]). Vem pré-configurada com Gutenberg
  (raiz) e Gutenberg em português (`search.opds/?query=l.pt`) [F55]. *Aceite:* um catálogo incluído no
  arquivo aparece na lista ao reabrir a tela.
- **RF-23 — Navegar OPDS 1.x (Atom).** Feeds de navegação e de aquisição, paginação ("próxima" e
  "anterior"), detalhes do livro (título, autor, resumo truncado, tamanho, quando informado).
  *Aceite:* partindo da raiz do Gutenberg, chegar à lista em português e avançar até a página 2.
- **RF-24 — Busca.** Campo de busca quando o catálogo anuncia OpenSearch. *Aceite:* buscar "Machado"
  no Gutenberg e ver resultados.
- **RF-25 — Download para o microSD.** Download em streaming direto para a coleção `/books/Downloads/`,
  seguindo redirecionamentos (301/302, HTTP → HTTPS) [F55]. No Gutenberg, a variante preferida é
  `.epub.noimages`: é menor e mantém a capa, conforme verificado em 05/12/2026 (ADR-0009). Se ela não
  existir, usa `.epub.images`. Mostra barra de progresso e permite cancelar.
  Grava num arquivo temporário e só renomeia ao terminar; falha ou cancelamento apagam o parcial. Avisa
  se o espaço livre não comporta o tamanho anunciado. *Aceite:* baixar um EPUB de ~1 MB; cancelar
  outro no meio e conferir que não sobra arquivo parcial.
- **RF-26 — Livro baixado na biblioteca.** O livro aparece na biblioteca com título e autor, sem passo
  manual, e abre normalmente. O nome do arquivo é saneado para FAT. *Aceite:* o critério de aceite da
  Fase 3 em `roadmap.md` (conectar → navegar → baixar → abrir).
- **RF-27 — Erros de rede.** Sem rede, senha errada, falha de DNS, erro de certificado/TLS, HTTP 4xx/5xx
  e timeout geram mensagens distintas em PT-BR, sem reinício. *Aceite:* simular cada caso (senha
  errada, URL inexistente, catálogo 401 como o Standard Ebooks [F57]) e ver a mensagem certa.

### 3.4 Fase 4 — Conversor no PC

- **RF-28 — Processamento em lote.** Recebe uma pasta (com subpastas) de EPUB e TXT e processa todos de
  uma vez, pela linha de comando, no Windows 11. *Aceite:* uma pasta com 30 livros mistos é
  processada num único comando.
- **RF-29 — Saída legível pelo aparelho.** Gera livros no formato definido em ADR, abertos pelo mesmo
  caminho dos EPUBs baixados por OPDS (a pesquisa recomenda EPUB otimizado — decisão no ADR).
  *Aceite:* todo livro convertido abre no aparelho.
- **RF-30 — Normalização.** Converte TXT em UTF-8, CP1252 ou ISO-8859-1 para UTF-8 (normalização
  definitiva; o aparelho também lê CP1252 por conta própria, conforme RF-05). Remove fontes embutidas,
  scripts, CSS que o aparelho não usa e **imagens do texto**, mantendo a capa reduzida em JPEG baseline
  (P-04, ADR-0008). Preserva as subpastas de origem como coleções. Pode inserir hífen suave (U+00AD) em
  português [F48]. *Aceite:* TXT em CP1252 com acentos aparece correto no aparelho.
- **RF-31 — Gravação verificada.** Copia para o microSD, confere a cópia (hash ou comparação) e não
  sobrescreve arquivo existente sem opção explícita. Rodar de novo não duplica livros. *Aceite:* rodar
  duas vezes seguidas não altera o resultado.
- **RF-32 — Relatório.** Lista livros convertidos, ignorados (DRM, formato não suportado) e com erro,
  sempre com o motivo. *Aceite:* um EPUB com DRM e um arquivo corrompido aparecem como ignorado e
  erro, respectivamente; os demais são gravados.

### 3.5 Fase 5 — Refinamento da experiência

- **RF-33 — Fonte e tamanho.** Pelo menos 2 famílias de fonte e 4 tamanhos, com repaginação que mantém
  o trecho atual na tela. *Aceite:* trocar o tamanho e ver o mesmo parágrafo na página exibida.
- **RF-34 — Margens e espaçamento.** 3 níveis de margem e 3 de entrelinha. *Aceite:* as mudanças se
  refletem na página e no cache (RF-16).
- **RF-35 — Temas.** Claro, sépia e escuro, aplicados também aos menus. *Aceite:* troca de tema sem
  reiniciar, com o texto legível nos três.
- **RF-36 — Brilho.** Ajuste manual com pelo menos 5 níveis. Modo automático pelo LDR, que tem faixa
  limitada e sofre interferência da luz da própria tela [F9]. *Aceite:* o brilho automático muda de
  forma perceptível entre um ambiente claro e um escuro, sem piscar.
- **RF-37 — Gestos de leitura.** Laterais viram a página; centro abre o menu de leitura (sumário,
  marcadores, aparência, brilho, biblioteca). *Aceite:* nenhuma ação de leitura frequente exige mais de
  2 toques.
- **RF-38 — Barra de status completa.** Percentual, título do capítulo, páginas restantes no capítulo e
  relógio (via NTP depois de qualquer conexão Wi-Fi; oculto se a hora for desconhecida). *Aceite:*
  com a hora sincronizada, o relógio fica correto até o desligamento.
- **RF-39 — Biblioteca completa.** Ordenação por recentes, título ou autor; destaque "Continuar
  lendo"; progresso de cada livro; remoção de livro com confirmação. Opção de abrir o último livro
  direto no boot. *Aceite:* com 200 livros, a ordenação e o "Continuar lendo" funcionam (meta M-01).
- **RF-40 — Marcadores.** Criar, listar, abrir e remover marcadores por livro. *Aceite:* um marcador
  sobrevive a reinício e a mudança de fonte.
- **RF-41 — Economia de energia automática.** Completa o RF-48 com **sono profundo automático** depois
  de um tempo configurável de tela apagada, *light sleep* na tela apagada se a medição mostrar ganho, e
  proteção contra despertar acidental (ADR-0010). O despertar retoma a mesma página. *Aceite:* o ciclo
  completo (escurecer → apagar → dormir → acordar) ocorre sem perder a posição, e o consumo de cada
  estado está medido (M-16).
- **RF-47 — Indicador de bateria.** Com `bateria.instalada=1`, a barra de status e a biblioteca mostram o
  nível da bateria em %, estimado pela tensão da célula lida no GPIO35 por divisor (ADR-0010). Abaixo do
  limiar "fraca", mostra um aviso. Abaixo de "crítica", grava a posição e dorme, despertando só pelo
  BOOT. A razão do divisor é calibrável contra um multímetro. A tensão já aparece no diagnóstico desde a
  Fase 1 (RF-11). *Aceite:* com a célula medida no multímetro, a tensão exibida difere ≤ 50 mV depois da
  calibração (meta proposta); simular a tensão crítica com fonte ajustável leva ao aviso e ao sono.
- **RF-42 — Configurações persistentes.** Todas as preferências ficam num arquivo no microSD, com
  valores padrão caso ele falte ou esteja corrompido. *Aceite:* apagar o arquivo restaura os padrões
  sem erro.

### 3.6 Fase 6 — Entrega 1.0

- **RF-43 — Gravação fácil.** Release no GitHub com binário pronto e instruções de gravação para
  quem não tem PlatformIO (avaliar gravação pelo navegador, ex. ESP Web Tools). *Aceite:* critério
  de aceite da Fase 6 em `roadmap.md`.
- **RF-44 — Manual do usuário em PT-BR.** Preparar o microSD, calibrar o toque, configurar Wi-Fi,
  usar o conversor e resolver problemas conhecidos (ex.: cabo USB-C↔USB-C não funciona no CYD2USB [F1]).
  *Aceite:* revisão seguindo o manual do zero.
- **RF-45 — Tela "Sobre".** Versão, licença GPL-3.0, link para o código-fonte e créditos das
  dependências e fontes. *(interpretação: atende ao espírito dos "Appropriate Legal Notices" da
  GPL-3.0, seções 0 e 5(d).)* *Aceite:* a tela existe e os créditos batem com o RNF-10.
- **RF-46 — Atualização OTA (opcional).** Avaliar; se adotada, falha na atualização nunca deixa o
  aparelho sem firmware utilizável. *Aceite:* definido apenas se a OTA for aprovada.

---

## 4. Requisitos não funcionais

| ID | Tema | Requisito | Desde |
|---|---|---|---|
| RNF-01 | Memória | Funciona no ESP32-WROOM-32 com 4 MB de flash e **sem PSRAM**. Nenhum requisito pode depender de RAM externa. | F1 |
| RNF-02 | Memória | Não usar framebuffer de 16 bpp da tela inteira (153.600 B não cabem como bloco único [F17][F18]). Nenhum arquivo, capítulo ou feed é carregado inteiro na RAM; ZIP, XHTML e OPDS são processados em streaming, com buffers de tamanho máximo definido. | F1 (TXT), F2, F3 |
| RNF-03 | Memória | Medir e registrar **heap livre, heap livre mínimo e maior bloco livre** (`heap_caps_get_largest_free_block`) em pontos fixos: pós-boot, livro aberto, pico de abertura de EPUB, pré-handshake TLS. Os pisos estão nas metas M-08 a M-10. A fragmentação é o risco principal [F12][F35]. | F1 |
| RNF-04 | Memória | Leitura e rede **não precisam coexistir**. O produto pode exigir que o usuário saia do livro para usar Wi-Fi/OPDS, liberando a memória do leitor (pesquisa §5.1, interpretação). | F3 |
| RNF-05 | Desempenho | Cumprir as metas M-01 a M-07 na placa real; a revisão final é feita na Fase 5. | F1–F5 |
| RNF-06 | Robustez | **EPUB, XML ou feed OPDS malformado nunca reinicia o aparelho** (sem *panic*, *watchdog* ou falta de memória). Limites explícitos para profundidade de tags, tamanho de atributo (feeds do Gutenberg trazem atributos `data:` de vários KB [F55]), tamanho descomprimido por entrada e taxa de compressão (proteção contra *zip bomb*). Corpus mínimo de 20 casos: ZIP truncado, CRC errado, sem `container.xml`, OPF sem spine, XHTML mal formado, capítulo vazio, capítulo de vários MB, codificação declarada errada, DRM, atributo gigante, aninhamento profundo. | F2, F3 |
| RNF-07 | Robustez | Gravações de progresso, configurações e índice são **atômicas** (arquivo temporário + renomear). Queda de energia ou remoção do cartão a qualquer momento não corrompe dados já salvos. | F1 |
| RNF-08 | Robustez | **Sem loop de reinicialização.** Se o aparelho reiniciar de forma inesperada com um livro aberto, no boot seguinte não reabre esse livro automaticamente: volta à biblioteca e marca o livro como problemático. | F2 |
| RNF-09 | Energia | **Prioridade** (uso com bateria, P-08). Sem espera ativa: a CPU fica ociosa enquanto aguarda toque (o IRQ do toque é consultado antes do SPI). Wi-Fi desligado fora da área de rede. Brilho por PWM; backlight apagado por inatividade desde a Fase 1. Consumo em leitura, tela apagada, sono profundo e desligado pela chave **medido e documentado** (M-16). A meta de autonomia é definida depois da primeira medição. | F1 (base), F5 |
| RNF-10 | Licenças | Todo código e dado embarcado deve ser compatível com **GPL-3.0** (MIT, BSD, zlib, Apache-2.0, FTL são compatíveis [F32]). **Proibido:** fontes IPA incluídas na LovyanGFX (IPA Font License, incompatível com GPL [F22][F32]); qualquer código do AKHYui/Ereader-CYD (**PolyForm Noncommercial** [F12]); código sem licença. Código MIT do CrossPoint só com aviso preservado, e somente o trie de hifenização **pt** (BSD-3) [F36][F37]. Fontes OFL: as de leitura ficam como arquivos separados no microSD; a de interface pode ficar embutida, mantendo aviso e licença OFL (P-03 resolvida, ADR-0004). Avisos de terceiros mantidos no repositório. | F1 |
| RNF-11 | i18n | Texto interno em **UTF-8**. Cobertura de glifos: ASCII imprimível, **Latin-1** (U+00A0–U+00FF), **Latin Extended-A** (U+0100–U+017F) e a pontuação tipográfica U+2013, U+2014, U+2018, U+2019, U+201C, U+201D, U+2026, U+00AD (pesquisa, recomendação 7). Glifo ausente vira substituto visível, sem travar. Interface **100% em PT-BR**, com os textos centralizados num único lugar. | F1 |
| RNF-12 | Usabilidade | Alvos de toque de pelo menos **40×40 px** (cerca de 7 mm nesta tela, cálculo aproximado) para compensar o toque resistivo. Feedback visual de toque em até 100 ms (M-04). | F1 |
| RNF-13 | Testabilidade | A lógica pura (UTF-8, quebra de linha, hifenização, paginação, parsers de ZIP, XML e OPDS) é testável no PC sem hardware. Cada fase tem um checklist de validação na placa. A estratégia fica em `docs/teste-hardware.md` e na arquitetura. | F1 |
| RNF-14 | Reprodutibilidade | Build reprodutível no Windows 11 com versões de plataforma e bibliotecas **fixadas**, sem "latest" [F62][F66]. | F1 |
| RNF-15 | Flash | O binário cabe na partição de app deixando possível um esquema OTA de duas partições em 4 MB (tamanhos definidos na arquitetura). As fontes de leitura ficam no microSD, não no binário. | F1 (monitorar), F6 |
| RNF-16 | Segurança | HTTPS valida o certificado do servidor (bundle de CAs), sem modo inseguro por padrão. HTTP só para catálogos que o usuário cadastrar explicitamente. Senhas de Wi-Fi nunca aparecem no log serial nem em texto puro no microSD. | F3 |
| RNF-17 | Conduta | Respeito aos catálogos: nada de pré-busca ou varredura automática, uma requisição por vez, ritmo humano e User-Agent genérico e identificável (política do Gutenberg contra acesso automatizado [F56]). | F3 |
| RNF-18 | Conversor | Roda no Windows 11 e tem testes automatizados. Falha em um livro não interrompe o lote. | F4 |
| RNF-19 | Hardware de bateria | Montagem **sem modificar a placa**: célula Li-ion/LiPo 1S com proteção, módulo carregador USB com proteção, chave liga/desliga (desligamento real), boost de 5 V sem auto-desligamento por carga baixa, ligado ao **VIN/GND do conector P1** (com Schottky em série recomendado), e divisor 100 kΩ/100 kΩ + 100 nF no **GPIO35 (P3)**. Tudo documentado no manual (RF-44), com a ordem de pinos conferida no multímetro. Decisão provisória — validar no hardware (ADR-0010). | F1 (desenho), F5 (validação), F6 (manual) |

---

## 5. Metas mensuráveis de experiência

> **Metas propostas, a validar no hardware na Fase 1.** Nenhum número abaixo foi medido. As metas de
> TXT, boot, toque e heap são aferidas na Fase 1. As de EPUB e rede são confirmadas ou revisadas na
> primeira medição das Fases 2 e 3. Toda revisão de meta deve ser registrada neste documento, com o
> valor medido.

Condições de medição: placa CYD2USB real, alimentação USB, microSD classe 10, fonte de leitura padrão,
retrato. Tempos medidos pelo próprio firmware (RF-11), com o percentil 95 de pelo menos 50 amostras
quando aplicável.

| ID | Meta | Valor proposto | Justificativa breve | Mede-se em |
|---|---|---|---|---|
| M-01 | Boot (ligar → biblioteca na tela), índice existente, até 200 livros | **≤ 3 s** | A biblioteca deve ler um índice pronto, sem varrer metadados de EPUB no boot. Ainda não há medição do boot do ESP32 + SD (suposição) | F1 (TXT), F5 (200 livros) |
| M-02 | Virada de página (toque solto → página completa), TXT e EPUB com cache | **≤ 300 ms (p95)**; desejável ≤ 200 ms | Transferir a tela inteira (153.600 B) leva ~31 ms a 40 MHz e ~15 ms a 80 MHz, sem overhead (cálculo; frequências da pesquisa §1.2 [F14][F15]). O restante do orçamento cobre desenhar glifos com antialiasing e ler a fonte do SD, que é o custo desconhecido | F1 / F2 |
| M-03 | Virada de página **sem** cache (primeira passagem num capítulo já aberto) | ≤ 500 ms (p95) | Inclui layout incremental. Margem acima da M-02 | F2 |
| M-04 | Feedback visual de toque em menus | ≤ 100 ms | Sensação de resposta imediata (suposição de ergonomia) | F1 |
| M-05 | Abrir TXT (até 10 MB) até a página salva | ≤ 1,5 s | O TXT pode ir direto à posição em bytes, então o tempo não deve crescer com o tamanho do arquivo (interpretação) | F1 |
| M-06 | Abrir EPUB **pela primeira vez** (sem cache) até a 1ª página exibida, capítulo de até 200 KB de XHTML descomprimido | ≤ 6 s | Inflate em streaming com janela de 32 KB [F35][F42] + SAX + layout. O CrossPoint aceita esse custo uma vez por capítulo e grava o cache [F34]. Não há número de velocidade de inflate no ESP32 (medir) | F2 |
| M-07 | Abrir EPUB **com cache** até a página salva; trocar de capítulo com cache | ≤ 1,5 s | O cache de layout no SD elimina inflate e layout [F34] | F2 |
| M-08 | Heap em leitura (pior ponto, EPUB aberto) | heap livre mínimo **≥ 40 KB**; maior bloco livre **≥ 16 KB** | Depois do boot, o maior bloco livre medido no CYD é de ~80 KB [F12]. O CrossPoint trabalha com ~50 KB livres em leitura [F39]. 16 KB permitem os segmentos de 8 KB da janela de inflate [F35] e buffers de SD com folga | F1 (TXT), F2 |
| M-09 | Estabilidade em uso longo: 2.000 viradas automáticas (RF-11) | **0 reinícios**; heap livre e maior bloco caem **≤ 2 KB** em relação à virada 10 | Detecta vazamento e fragmentação progressiva, o risco principal sem PSRAM [F35] | F1, F2, F5 |
| M-10 | Heap antes do handshake TLS (modo rede) | heap livre **≥ 60 KB**; maior bloco **≥ 20 KB** | TLS consome ~42 KB no padrão e ~22 KB com buffers dinâmicos [F49]. O buffer de recepção pode chegar a ~16,7 KB contíguos se o servidor ignorar o *max_fragment_length* [F39] | F1 (medição exploratória), F3 |
| M-11 | Corpus de EPUBs malformados (RNF-06) | **0 reinícios** em ≥ 20 casos | Critério de aceite da Fase 2 em `roadmap.md` | F2 |
| M-12 | Precisão do toque após calibração | ≥ 95% de acerto em alvos de 40×40 px | O toque resistivo é impreciso (risco no plano). 40 px ≈ 7 mm | F1 |
| M-13 | Download | Arquivo de 1 MB sem reinício; progresso atualizado ≥ 1 vez/s. Sem meta de velocidade (depende da rede) | Streaming direto para o SD (pesquisa §5.1) | F3 |
| M-14 | Indexar livro novo na biblioteca | ≤ 1 s por EPUB novo; abrir a biblioteca sem mudanças ≤ 1 s | Os metadados exigem ler o OPF dentro do ZIP; deve ser feito uma vez e guardado no índice (interpretação) | F2 |
| M-15 | Despertar do sono profundo (toque ou BOOT → página na tela) | ≤ 3 s | O despertar refaz o boot, então segue a M-01 (suposição) | F1 |
| M-16 | Consumo por estado (leitura com brilho padrão, tela apagada, sono profundo, desligado pela chave) | **medir e registrar**; meta de autonomia definida na Fase 5 com base na medição | Pelo esquemático do CYD original, os reguladores AMS1117 e o CH340C seguem alimentados no sono, e o sono profundo da placa deve ficar na faixa de mA (interpretação, ADR-0010) | F1 (medição), F5 |

---

## 6. Fora de escopo

| Item | Situação |
|---|---|
| Livros com DRM (Kindle/Amazon, Adobe DRM) | **Permanente** |
| Catálogos que exigem login ou OPDS autenticado (ex.: Standard Ebooks, restrito a patronos [F57]) | Fora da 1.0 |
| OPDS 2.0 (JSON) | Fora da 1.0 (o calibre também serve OPDS 1 [F59]) |
| Sites com desafio anti-bot (ex.: Wikisource/WS Export [F60]) | Fora |
| Atualização OTA | Não antes da Fase 6, e só se aprovada (RF-46) |
| PDF, MOBI/AZW/KF8, CBZ/HQ, FB2, DOCX no aparelho | Fora (o conversor pode, no futuro, aceitar mais formatos de entrada) |
| CSS completo (floats, posicionamento, fontes embutidas), JavaScript, MathML, SVG | Fora |
| Links internos e notas de rodapé interativas | Fora da 1.0 (o texto das notas aparece no fluxo) |
| Imagens dentro do texto do livro | Fora da 1.0 (P-04); a 1.0 mostra só a miniatura da capa |
| Carregar a bateria enquanto lê | Fora da 1.0 (exige módulo com *power-path*; ADR-0010) |
| Realces, anotações, dicionário, sincronização em nuvem ou entre aparelhos | Fora da 1.0 |
| Bluetooth, áudio/TTS (apesar do alto-falante na placa) | Fora |
| Idiomas RTL e CJK | Fora |
| Wi-Fi corporativo (802.1X), portal cativo, 5 GHz | Fora (o hardware só tem 2,4 GHz) |
| Enviar livros ao aparelho por Wi-Fi (servidor web no CYD) | Fora da 1.0; candidato pós-1.0 |
| Vários usuários ou perfis | Fora |

---

## 7. Premissas e perguntas em aberto

### 7.1 Premissas

| ID | Premissa | Status |
|---|---|---|
| PR-01 | A placa é CYD2USB com ST7789, BGR e inversão desligada | Fontes concordam [F3][F11][F12]; **confirmar na placa** (lotes variam) |
| PR-02 | Orientação retrato 240×320 | Premissa do plano; o alinhamento do toque em retrato não foi verificado [F14] |
| PR-03 | microSD FAT32 de até 32 GB | Suposição |
| PR-04 | Wi-Fi doméstico WPA2-Personal, 2,4 GHz | Suposição |
| PR-05 | Livros típicos: EPUB de até 5 MB, capítulos de até 200 KB de XHTML | Suposição; capítulos maiores devem funcionar (RNF-06), apenas mais devagar |
| PR-06 | Fluxo normal de rede: navegar → baixar → sair da rede → ler (sem ler e baixar ao mesmo tempo) | Decorre do RNF-04 |
| PR-07 | A Fase 6 faz parte do produto | O plano marca essa fase como recomendação, ainda não confirmada |

### 7.2 Perguntas em aberto

| ID | Pergunta | Quem resolve / quando |
|---|---|---|
| P-01 | Qual painel e orientação de toque a placa física tem? | Teste na placa, Fase 1 (o firmware detecta pelo ID; ADR-0002) |
| P-07 | O despertar pelo toque (`ext0` no GPIO36) e pelo BOOT (`ext1` no GPIO0) funciona na placa, inclusive os dois juntos? Quanto a placa consome dormindo? **Decisão provisória no ADR-0010**; falta validar | Teste na placa, Fase 1 (checklist) |
| P-09 | Que catálogos pré-configurar além do Gutenberg? O acervo em português da Unglue.it não foi verificado [F58]. Também falta saber se o servidor calibre local entra no manual | Fase 3 |
| P-10 | Os nomes de arquivo com acentos no FAT (nomes longos) funcionam com a biblioteca `SD` do core? | Teste, Fase 1 |
| P-12 | A ordem dos pinos do conector P3 (GPIO35/GND) e a ligação do VIN no CYD2USB são iguais às do esquemático do CYD original [A1 da arquitetura]? | Multímetro, antes de montar a bateria |

### 7.3 Perguntas resolvidas

| ID | Resposta | Onde |
|---|---|---|
| P-02 | Renderização em **faixas de 16 bpp** (240×40, duas faixas). O sprite de 4 bpp foi descartado, então não é preciso testá-lo | ADR-0004 |
| P-03 | Sim. Uma fonte OFL embutida é um trabalho agregado e continua sob a OFL (OFL-FAQ 1.2 e 1.21), com aviso e licença no repositório e na tela "Sobre". A fonte de UI (Noto Sans) fica na flash, e as de leitura (Literata) no SD. É interpretação, não parecer jurídico | ADR-0004 |
| P-04 | **Usuário, 05/12/2026:** a 1.0 mostra **só miniaturas de capa** na biblioteca; imagens no texto ficam para depois da 1.0. O download do Gutenberg prefere `.epub.noimages`, que mantém a capa (verificado em 05/12/2026) | RF-14, RF-19, RF-25, ADR-0006, ADR-0009 |
| P-05 | **Usuário, 05/12/2026:** um TXT em CP1252 é convertido **no aparelho** (detecção + transcodificação na leitura) **e** no conversor de PC | RF-05, RF-30, ADR-0005 |
| P-06 | **Usuário, 05/12/2026:** as subpastas de `/books` aparecem como **coleções** | RF-04, ADR-0012 |
| P-08 | **Usuário, 05/12/2026:** uso portátil com **bateria de lítio**, e economia de energia é prioridade. Hardware externo, leitura da tensão e despertar no ADR-0010; metas de consumo e autonomia definidas depois da medição (M-16) | RF-41, RF-47, RF-48, RNF-09, RNF-19, M-15, M-16 |
| P-11 | Arduino-ESP32 **3.3.12** (`espressif32 @ 8.0.0`), fixado. O 4.0 será reavaliado no início da Fase 3 | ADR-0001 |

---

## 8. Como os requisitos serão verificados

- **Testes nativos no PC:** RF-05, RF-06, RF-15, RF-18 e os parsers dos RF-13, RF-17 e RF-23. Também
  o corpus de malformados do RNF-06, na parte de lógica pura, e o conversor (RF-28 a RF-32).
- **Checklist na placa:** tela, toque, SD, metas M-01 a M-14 (com os números do RF-11) e cenários
  de energia e rede.
- **Corpus de livros:** 10 EPUBs reais do Gutenberg em português + 20 casos malformados + TXTs de
  teste de caracteres. O corpus fica versionado (é domínio público ou foi gerado pelo projeto).

---

## 9. Rastreabilidade

### 9.1 RF → fase

| Fase | Requisitos funcionais | Total |
|---|---|---|
| 1 — Fundação | RF-01, RF-02, RF-03, RF-04, RF-05, RF-06, RF-07, RF-08, RF-09, RF-10, RF-11, RF-12, RF-48 | 13 |
| 2 — EPUB | RF-13, RF-14, RF-15, RF-16, RF-17, RF-18, RF-19, RF-20 | 8 |
| 3 — Wi-Fi + OPDS | RF-21, RF-22, RF-23, RF-24, RF-25, RF-26, RF-27 | 7 |
| 4 — Conversor no PC | RF-28, RF-29, RF-30, RF-31, RF-32 | 5 |
| 5 — Refinamento | RF-33, RF-34, RF-35, RF-36, RF-37, RF-38, RF-39, RF-40, RF-41, RF-42, RF-47 | 11 |
| 6 — Entrega 1.0 | RF-43, RF-44, RF-45, RF-46 (opcional) | 4 |
| **Total** | | **48** |

### 9.2 Metas → fase de validação

| Fase | Metas validadas |
|---|---|
| 1 | M-01 (parcial), M-02 (TXT), M-04, M-05, M-08 (TXT), M-09 (TXT), M-10 (exploratória), M-12, M-15, M-16 (primeira medição) |
| 2 | M-02 (EPUB), M-03, M-06, M-07, M-08, M-09, M-11, M-14 |
| 3 | M-10, M-13 |
| 5 | Revisão de todas as metas (critério de aceite da Fase 5); M-01 com 200 livros; M-16 com meta de autonomia |
