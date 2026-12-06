# Conversor de PC (`cyd-convert`)

Ferramenta de linha de comando da **Fase 4** (RF-28 a RF-32, RNF-18). Ela prepara uma pasta de livros no
PC e grava o resultado no cartão microSD, pronto para o aparelho. A decisão de formato está no
ADR-0008: **EPUB otimizado e TXT em UTF-8, sem formato próprio**. Os limites que o EPUB gerado respeita
vêm do ADR-0006, e o layout do cartão vem do ADR-0012.

Código em `tools/converter/`. Testes em `tools/converter/tests/`.

## O que faz

| Entrada | Saída | O que muda |
|---|---|---|
| `.epub` | `.epub` otimizado (mantém a versão 2 ou 3 da origem) | ver "EPUB" abaixo |
| `.txt` | `.txt` em UTF-8 sem BOM, quebras `\n` | codificação detectada e convertida |
| `.html`, `.htm`, `.xhtml` | `.epub` (EPUB 3) | mesmo tratamento dos capítulos de EPUB |
| outros (`.pdf`, `.mobi`…) | nada | aparecem no relatório como "ignorado: formato não suportado" |

### EPUB

O livro é lido de forma tolerante e **reescrito do zero**:

- `mimetype` como primeira entrada, sem compressão, com `application/epub+zip`;
- `META-INF/container.xml` → `OEBPS/content.opf` → capítulos em `OEBPS/text/c0001.xhtml`…;
- capítulos em **XHTML bem-formado, UTF-8**, só com o que o aparelho usa (RF-14): `p`, `h1`–`h6`, `b`,
  `strong`, `i`, `em`, `br`, `hr`, `ul`, `ol`, `li`, `blockquote`, `div` e `a` (links internos e âncoras);
- **saem** scripts, folhas de estilo, atributos `style`, fontes embutidas e a `encryption.xml` de
  ofuscação de fonte. Ênfase feita por CSS simples (`.classe { font-style: italic }`, `font-weight: bold`)
  vira `<i>`/`<b>`;
- tabelas viram texto linear (uma linha por `tr`); tags desconhecidas somem, mas o texto delas fica;
- **imagens do texto saem** (P-04). No lugar fica o mesmo marcador que o aparelho mostraria:
  `[imagem]` ou `[imagem: texto alternativo]`. Uma página que só tinha imagem (a página de capa, uma
  gravura) sai do spine;
- **capa**: achada por `properties="cover-image"`, `<meta name="cover">`, `<guide type="cover">` ou pelo
  nome. É reduzida para caber em **120×160 px** (sem ampliar) e recodificada como **JPEG baseline**
  (não progressivo), em RGB, qualidade 85. Capa corrompida ou com dimensão absurda é removida, com
  aviso;
- **sumário**: NCX no EPUB 2 e documento `nav` no EPUB 3, refeitos a partir do original. Entradas que
  apontam para capítulos inexistentes saem. Sem sumário aproveitável, um novo é gerado a partir dos
  títulos dos capítulos;
- **capítulos grandes** (acima de 256 KB de XHTML) são divididos entre blocos ou, se preciso, dentro de
  um parágrafo gigante. Links e sumário são corrigidos para a parte certa;
- **metadados**: título, autores, idioma e identificador do OPF. Sem título, usa o nome do arquivo. Sem
  identificador, gera um estável a partir do conteúdo;
- **saída determinística**: o mesmo livro com as mesmas opções gera sempre os mesmos bytes.

Erros comuns que o aparelho recusaria são **consertados** (ADR-0008 §2), com aviso no relatório:

| Problema na origem | O que o conversor faz |
|---|---|
| sem `mimetype`, fora de ordem, comprimido ou com conteúdo errado | gera um `mimetype` correto |
| sem `container.xml`, quebrado ou apontando para OPF inexistente | usa o único `.opf` do ZIP (se houver vários, é erro) |
| OPF sem spine ou com spine vazio | usa os XHTML do manifest, na ordem |
| itemref ou item do manifest inválido, arquivo ausente, capítulo vazio | pula o item |
| capítulo com CRC errado, método de compressão desconhecido ou tamanho declarado falso | pula o capítulo |
| capítulo acima de 16 MB descomprimidos (zip bomb) | pula o capítulo |
| XHTML mal formado, tags sem fechar, entidades desconhecidas | normaliza; entidade numérica inválida vira U+FFFD |
| aninhamento profundo (milhares de níveis) | achata acima de 24 níveis |
| atributos gigantes (`data:` de 64 KB, `style` enorme) | descarta |
| codificação declarada errada (diz UTF-8, mas é CP1252) ou ISO-8859-1/CP1252 declarada | converte para UTF-8 |
| caminhos que escapam do container (`../../x`, `/abs`) | ignora |
| nomes internos com acento ou `%XX` | resolve e renomeia para nomes ASCII simples |

O que **não tem conserto** vira erro, com o motivo: arquivo de 0 byte, ZIP truncado ou com diretório
central corrompido, ZIP vazio, arquivo que não é ZIP, ZIP com senha, livro sem nenhum capítulo legível.

### TXT

- Codificação detectada pela regra do firmware (ADR-0005 §7), aplicada ao **arquivo inteiro**: BOM UTF-8
  → UTF-8; nenhum byte inválido → UTF-8; senão, UTF-8 se as sequências válidas forem ao menos 1/4 das
  inválidas, e CP1252 nos demais casos (cobre o ISO-8859-1). Os 5 bytes indefinidos do CP1252 viram
  U+FFFD, como no aparelho. UTF-16 com BOM também é aceito.
- Saída em UTF-8 **sem BOM**, com `\r\n` e `\r` trocados por `\n`.
- Arquivo vazio ou só com espaços é ignorado (com motivo).
- Cabeçalho e rodapé do Project Gutenberg **ficam**, a não ser com `--strip-gutenberg` (ver "Limites").

### Onde grava

```
<destino>\books\<subpastas da origem>\<nome>.epub|.txt
```

- As **subpastas da entrada viram coleções** (P-06, ADR-0012). A pasta passada na linha de comando é a
  raiz: `C:\Livros\Machado\Dom Casmurro.epub` vai para `D:\books\Machado\Dom Casmurro.epub`.
- Um arquivo passado diretamente vai para a raiz de `books\`.
- Se o destino já se chama `books` (ex.: `--out D:\books`), grava nele, sem criar `books\books`.
- `--by-author` troca as subpastas por uma coleção por autor (o primeiro `dc:creator`; no TXT, a linha
  `Author:` do Gutenberg; sem autor, "Autor desconhecido").
- **Nunca** grava em `\.cyd\`, que é do firmware, e nunca gera cache, índice nem miniatura do aparelho
  (ADR-0008 §5).

### Nomes de arquivo

- Seguros para FAT32: `< > : " / \ | ? *` e caracteres de controle saem ou são trocados (`:` vira ` -`),
  nomes reservados do Windows (`CON`, `LPT1`…) ganham `_`, e pontos e espaços nas pontas saem. O ponto
  inicial também sai, porque o firmware ignora nomes que começam com `.` (ADR-0012).
- **Acentos são mantidos** (nomes longos do FAT). A P-10 (acentos com a biblioteca `SD`) ainda está em
  validação; se der problema, use `--ascii-names`.
- O caminho completo no aparelho (`/books/...`) cabe em **159 bytes UTF-8**, porque o firmware usa
  buffers de 160 bytes com o terminador (`kPathMax`). Coleções longas são encurtadas primeiro, depois o
  nome. Até 4 níveis de coleção; níveis além do 4º são juntados no 4º com ` - `.
- Colisões (inclusive só de maiúsculas/minúsculas, que o FAT não diferencia) ganham ` (2)`, ` (3)`…

### Gravação verificada e idempotente (RF-31)

- Cada arquivo é gravado num temporário oculto (`.<nome>.cydtmp`), relido e conferido por SHA-256, e só
  então troca o definitivo. Depois da troca, é conferido de novo.
- O estado fica em `books\.cyd-convert.json` (oculto para o aparelho): origem, hash da origem, opções e
  hash da saída.
- Rodar de novo **não duplica nem regrava**: origem igual, mesmas opções e saída intacta dão
  "inalterado". Mesmo sem o arquivo de estado, uma saída idêntica à existente é reconhecida.
- Origem alterada → o arquivo gerado antes pelo conversor é **atualizado**.
- Um arquivo no destino que **não** foi gerado pelo conversor (ou que foi editado depois) **nunca é
  sobrescrito** sem `--force`: o livro aparece como erro, com o motivo.
- O conversor **nunca apaga** nada: livros removidos da origem continuam no cartão.

## Instalação

Python 3.10 ou mais novo (Windows 11 é a plataforma principal; Linux e macOS também funcionam).

```
python -m pip install --user -r tools\converter\requirements.txt
```

Só a biblioteca padrão é obrigatória. A **Pillow** é opcional: sem ela, a capa é **removida** em vez de
reduzida, e o relatório avisa. O `pytest` só é necessário para rodar os testes.

## Exemplos (Windows)

```
:: pasta inteira para o cartão em D:
python tools\converter\cyd_convert.py C:\Livros --out D:\

:: ver o que seria feito, sem gravar nada
python tools\converter\cyd_convert.py C:\Livros --out D:\ --dry-run

:: vários arquivos e pastas, organizados por autor, sem acentos nos nomes
python tools\converter\cyd_convert.py "C:\Downloads\Dom Casmurro.epub" C:\Livros\Contos --out D:\ --by-author --ascii-names

:: preparar numa pasta local para copiar depois
python tools\converter\cyd_convert.py C:\Livros --out C:\Temp\cartao

:: TXT do Gutenberg sem cabeçalho e rodapé
python tools\converter\cyd_convert.py C:\Livros\gutenberg --out D:\ --strip-gutenberg

:: reconverter tudo (por exemplo, depois de atualizar o conversor)
python tools\converter\cyd_convert.py C:\Livros --out D:\ --force
```

Exemplo de relatório:

```
Situação    Origem                         Destino / motivo
----------- ------------------------------ ------------------------------
convertido  Contos/conto.txt               books/Contos/conto.txt
                                             aviso: convertido de CP1252 para UTF-8
convertido  Machado/Dom Casmurro.epub      books/Machado/Dom Casmurro.epub
ignorado    Loja/comprado.epub             Livro protegido por DRM — não suportado
erro        Velhos/quebrado.epub           não é um ZIP válido: EPUB corrompido ou truncado (...)
ignorado    manual.pdf                     formato não suportado (.pdf)

Resumo: convertidos: 2 | atualizados: 0 | inalterados: 0 | ignorados: 2 | erros: 1
```

## Opções

| Opção | Efeito |
|---|---|
| `ENTRADA …` | arquivos e/ou pastas (busca recursiva; pastas e arquivos que começam com `.` são pulados) |
| `-o`, `--out DESTINO` | raiz do cartão (`D:\`) ou qualquer pasta; grava em `DESTINO\books` (obrigatória) |
| `--by-author` | coleção por autor, em vez das subpastas da origem |
| `--ascii-names` | nomes de arquivo e pasta sem acentos (`Coração` → `Coracao`) |
| `--strip-gutenberg` | tira cabeçalho e rodapé do Project Gutenberg dos TXT (padrão: mantém) |
| `--force` | reconverte e regrava tudo, inclusive por cima de arquivos que não foram gerados pelo conversor |
| `-n`, `--dry-run` | converte em memória e mostra o relatório, sem gravar nada |
| `--cover-size LxA` | caixa máxima da capa em pixels (padrão `120x160`) |
| `--no-cover` | remove também a capa (o aparelho gera uma capa sintética) |
| `--max-chapter-kb KB` | tamanho a partir do qual um capítulo é dividido (padrão 256; de 16 a 4096) |
| `--version` | versão do conversor |

**Código de saída:** `0` sem erros (livros ignorados não contam como erro), `1` se algum livro deu erro,
`2` para erro de uso (entrada inexistente, opção inválida). Um livro com falha nunca interrompe o lote
(RNF-18).

## Limites e parâmetros

| Parâmetro | Valor | Origem |
|---|---|---|
| Capa | cabe em 120×160 px, JPEG baseline RGB | o ADR-0006 não fixa tamanho; 120×160 é a miniatura da biblioteca (decisão deste conversor) |
| Divisão de capítulo | 256 KB de XHTML | PR-05 (capítulos típicos até 200 KB); o teto do aparelho é 8 MB (ADR-0006 §2) |
| Taxa de compressão por entrada | acima de 99:1 a entrada vai sem compressão | ADR-0006 §2 (o aparelho recusa acima de 100:1) |
| Entrada de origem | até 16 MB descomprimidos; acima disso, é pulada como zip bomb | proteção do PC |
| Profundidade de elementos | 24 níveis no XHTML gerado | ADR-0006 §3 / RNF-06 |
| Níveis do sumário | até 6 | — |
| Caminho no aparelho | até 159 bytes UTF-8 | `kPathMax = 160` no firmware (ADR-0012) |
| Coleções | até 4 níveis | ADR-0012 §1 |

Outros limites:

- **Hífen suave** (U+00AD, Pyphen) previsto como opcional no ADR-0008 **ainda não foi implementado**.
  Hífens suaves que já existem no texto são mantidos.
- **CSS:** só ênfase simples por classe ou `style` é preservada. Alinhamento, recuos e tamanhos saem.
- **Imagens no texto:** saem todas (P-04). Quando o aparelho passar a exibir imagens (pós-1.0), o
  conversor terá de mudar.
- **Notas e links externos:** links internos são refeitos; `http`, `https` e `mailto` são mantidos;
  os demais saem (o texto do link fica).
- **`--strip-gutenberg`:** pela nossa leitura da licença do Project Gutenberg (interpretação, não
  parecer), quem tira o cabeçalho e o rodapé precisa tirar também toda menção ao Project Gutenberg. O
  conversor só tira o bloco entre os marcadores `*** START/END OF THE PROJECT GUTENBERG EBOOK ***`;
  menções no meio do texto continuam. Para uso pessoal no aparelho, isso não importa; para
  redistribuir, confira <https://www.gutenberg.org/policy/license.html>.

## O que o conversor nunca faz

- **Nunca remove nem contorna DRM.** Um EPUB com `META-INF/encryption.xml` cifrando conteúdo (Adobe
  ADEPT, Readium LCP etc.), com chave cifrada ou com `sinf.xml` (Apple) é **ignorado** com a mensagem
  "Livro protegido por DRM — não suportado" (RF-20, ADR-0006 §9). Uma `encryption.xml` ilegível também
  é tratada como DRM, por precaução. A ofuscação de fonte do IDPF e da Adobe não é DRM: o livro é
  convertido, e a fonte sai.
- Não abre ZIP com senha.
- Não apaga arquivos do cartão nem sobrescreve arquivos alheios sem `--force`.
- Não grava em `\.cyd\` nem gera cache, índice ou miniatura do aparelho.
- Não acessa a rede.

## Testes

```
python -m pip install --user pytest pillow
python -m pytest tools/converter/tests -q
```

A suíte lê as fixtures no lugar (`test/fixtures/txt` e os 59 casos de `test/fixtures/epub`), sem copiar
nada para o repositório; os testes de lote montam pastas temporárias. Cobre:

- os 59 casos do corpus de EPUB: cada um vira um EPUB válido ou é recusado com motivo, nunca com
  exceção; os casos REJEITAR consertáveis (r01–r03, r05, r06) são recuperados; DRM é ignorado e os
  ilegíveis são erro;
- validação estrutural independente do EPUB gerado (`tests/epubcheck.py`): `mimetype` primeiro e STORED,
  container → OPF → itens e spine existentes, XHTML bem-formado (parser XML estrito), sumário apontando
  para o spine, no máximo uma imagem (a capa, JPEG baseline), entradas ≤ 8 MB e razão ≤ 100:1;
- mutação aleatória de bytes e marcação aleatória (determinísticas), sem nenhuma exceção crua;
- detecção de codificação (UTF-8, BOM, CRLF, CR, CP1252, ISO-8859-1, UTF-8 inválido contra o oráculo
  `utf8_invalido.esperado.txt`, par UTF-8 acidental em CP1252) e `--strip-gutenberg`;
- nomes FAT32, limite de 159 bytes, colisões, `--ascii-names`;
- lote: coleções, `--by-author`, relatório, código de saída, idempotência (sem regravar nem mudar a data
  dos arquivos), `--force`, `--dry-run`, arquivo alheio preservado, origem alterada, saída dentro da
  entrada.

## Decisões de interpretação

Pontos que os ADRs não fixavam, resolvidos aqui (revisar se um ADR mudar):

1. **Tamanho da capa:** o ADR-0006 manda JPEG baseline, mas não fixa o tamanho. Padrão de 120×160 px,
   configurável com `--cover-size`.
2. **Limite de capítulo:** o ADR-0006 dá o teto do aparelho (8 MB por entrada, razão de 100:1). O
   conversor divide acima de 256 KB, para a primeira abertura do capítulo no aparelho ficar no caso típico
   (PR-05), e grava sem compressão a entrada que passaria de 99:1.
3. **Casos REJEITAR do corpus:** o MANIFEST descreve o aparelho. O conversor conserta o que o ADR-0008
   chama de "erros comuns" (container ausente ou quebrado com um único OPF, spine ausente ou vazio) e
   avisa no relatório.
4. **Imagem no texto:** vira o marcador de texto que o aparelho já mostraria (RF-14), e não some sem
   deixar rastro.
5. **Detecção de codificação** no arquivo inteiro, e não só nos primeiros 16 KB como no aparelho: o PC faz
   a conversão definitiva.
6. **Arquivo alheio no destino** conta como erro (o livro não foi entregue) e nunca é sobrescrito sem
   `--force` (RF-31).
7. **ZIP com senha** é erro, e não "ignorado por DRM": não é DRM de livro, é um arquivo que o conversor
   não sabe abrir.
