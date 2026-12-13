# Corpus de EPUBs de teste

Gerado por `tools/fixtures/gen_epub_corpus.py` — **não edite à mão**; altere o script e rode
`python -I tools/fixtures/gen_epub_corpus.py`. A mesma tabela existe em `manifest.json` para os
testes automatizados no PC.

Regra geral (RNF-06, RF-20, meta M-11): **nenhum caso pode reiniciar o aparelho** (sem *panic*,
*watchdog* ou falta de memória). A coluna *Esperado* é o comportamento **mínimo aceitável**;
*Ideal* (quando houver) é o comportamento desejável se couber no orçamento de memória.

Categorias:

- **ABRIR** — abrir normalmente.
- **DEGRADADO** — abrir com conteúdo degradado (partes puladas/substituídas, aviso curto).
- **REJEITAR** — recusar com mensagem amigável e voltar à biblioteca. Mensagem padrão: "Não foi possível abrir este livro";
  DRM: "Livro protegido por DRM — não suportado".

Esta é uma proposta de comportamento esperado para os testes; a decisão final cabe à
arquitetura/ADRs. Se um ADR mudar uma categoria, atualize o script.

Total: **61 casos** (28 ABRIR, 20 DEGRADADO, 13 REJEITAR).

| # | Arquivo | Bytes | Categoria | O que testa | Esperado no aparelho | Ideal |
|---|---|---:|---|---|---|---|
| 1 | `v01_epub2_ncx.epub` | 4009 | ABRIR | EPUB 2.0.1 mínimo válido, 3 capítulos, sumário em NCX, DOCTYPE XHTML 1.1. | Abre; título/autor do OPF na biblioteca; sumário com 3 entradas (NCX). |  |
| 2 | `v02_epub3_nav.epub` | 3851 | ABRIR | EPUB 3 mínimo válido só com documento nav (sem NCX). | Abre; sumário vem do nav (3 entradas). |  |
| 3 | `v03_epub3_nav_e_ncx.epub` | 4323 | ABRIR | EPUB 3 com nav e NCX ao mesmo tempo (padrão do Gutenberg epub3). | Abre; usa o nav (preferência EPUB 3) e ignora o NCX sem erro. |  |
| 4 | `v04_epub3_capa_png.epub` | 10578 | ABRIR | EPUB 3 com capa PNG 48x72 (manifest properties="cover-image") e capa.xhtml. | Abre; capa.xhtml mostra a imagem ou o marcador "[imagem]" (P-04); miniatura opcional (RF-19). |  |
| 5 | `v05_epub2_capa_jpeg.epub` | 3833 | ABRIR | EPUB 2 com capa JPEG baseline 48x72 em tons de cinza (\<meta name="cover"\> + \<guide\>). | Abre; capa reconhecida pelo meta cover; imagem ou "[imagem]". |  |
| 6 | `v06_epub3_sumario_aninhado_12cap.epub` | 15359 | ABRIR | 12 capítulos, sumário aninhado em 2 níveis (nav + NCX) com âncoras (#s1, #s2). | Abre; sumário mostra hierarquia (ou achatada); entrada com âncora leva ao capítulo certo. |  |
| 7 | `v07_entradas_stored.epub` | 6097 | ABRIR | Todas as entradas sem compressão (método 0, STORED). | Abre normalmente (leitura sem inflate). |  |
| 8 | `v08_data_descriptor_deflate.epub` | 3947 | ABRIR | Entradas DEFLATE com bit 3 (data descriptor com assinatura); CRC e tamanhos zerados no cabeçalho local. | Abre; o leitor usa o diretório central para tamanhos/CRC. |  |
| 9 | `v09_data_descriptor_stored_sem_assinatura.epub` | 6169 | ABRIR | Entradas STORED com data descriptor SEM assinatura (combinação que leitores só de streaming não conseguem delimitar). | Abre usando o diretório central. Leitor só de streaming falharia: o parser deve usar o diretório central. |  |
| 10 | `v10_nomes_internos_acentuados.epub` | 4609 | ABRIR | Nomes de entradas com acentos (flag UTF-8, bit 11); hrefs no OPF ora percent-encoded, ora UTF-8 cru. | Abre os 3 capítulos; resolve href percent-encoded e UTF-8 para o mesmo nome de entrada. |  |
| 11 | `v11_nome_do_arquivo_acentuado_Coração_Ação.epub` | 2992 | ABRIR | Nome do ARQUIVO .epub com acentos (nome longo FAT32/LFN). Conteúdo é um EPUB 3 válido. | Aparece na biblioteca com o nome correto (RF-04) e abre. |  |
| 12 | `v12_zip64.epub` | 4215 | ABRIR | Registros Zip64: EOCD64 + localizador, campos do EOCD em 0xFFFF/0xFFFFFFFF, extra 0x0001 com tamanhos/offset. | Abre se o parser suporta Zip64; senão REJEITA com mensagem amigável. Nunca trava. | Abrir (arquivos pequenos com Zip64 existem na prática, gerados por ferramentas de streaming). |
| 13 | `v13_opf_na_raiz.epub` | 3783 | ABRIR | OPF na raiz do ZIP (full-path="content.opf"), sem pasta OEBPS. | Abre; hrefs resolvidos em relação à raiz. |  |
| 14 | `v14_comentario_eocd_64k.epub` | 68516 | ABRIR | EOCD com comentário de 65.535 bytes (o máximo); obriga a busca reversa do EOCD a varrer ~64 KB. | Abre; a busca do EOCD lê o fim do arquivo em blocos, sem alocar 64 KB de uma vez se não couber. |  |
| 15 | `v15_extra_local_difere_central.epub` | 4110 | ABRIR | Campo extra do cabeçalho local (0x5455 de 9 bytes + 0x7875) diferente do central (0x5455 de 5 bytes), como no Info-ZIP. | Abre; o início dos dados é calculado pelo comprimento do extra LOCAL, não do central. |  |
| 16 | `v16_xhtml_bom_doctype_entidades.epub` | 2715 | ABRIR | Capítulo XHTML 1.1 com BOM UTF-8, DOCTYPE externo e entidades HTML nomeadas (\&nbsp; \&mdash; \&hellip; \&laquo; \&ccedil;...). | Abre; BOM ignorado; entidades nomeadas comuns convertidas (RF-14); DTD externo nunca é baixado. |  |
| 17 | `v17_xhtml_latin1_declarado.epub` | 2620 | DEGRADADO | Capítulo com \<?xml encoding="ISO-8859-1"?\> e bytes realmente em ISO-8859-1 (declaração correta, mas não UTF-8). | No mínimo abre com acentos trocados por substituto visível; nunca trava. | ABRIR: transcodificar ISO-8859-1/windows-1252 declarados para UTF-8 (tabela de 256 entradas). |
| 18 | `v18_sem_metadados.epub` | 2933 | ABRIR | OPF sem dc:title e sem dc:creator. | Abre; biblioteca usa o nome do arquivo como título (RF-19). |  |
| 19 | `v19_titulo_gigante_latinA.epub` | 3092 | ABRIR | Título de ~600 caracteres e autor com Latin Extended-A (Ł ř Ğ ş Ō ő ű). | Abre; título truncado com reticências na biblioteca; glifos do RNF-11 corretos. |  |
| 20 | `v20_entrada_duplicada.epub` | 4185 | ABRIR | Duas entradas ZIP com o mesmo nome (OEBPS/capitulo02.xhtml), conteúdos diferentes. | Abre; usa uma das versões de forma determinística (primeira ou última); sem travar. |  |
| 21 | `v21_ofuscacao_fonte_idpf.epub` | 4506 | ABRIR | META-INF/encryption.xml só com ofuscação de fonte IDPF (http://www.idpf.org/2008/embedding) — não é DRM. | Abre normalmente; ignora a fonte embutida; NÃO mostra a mensagem de DRM. |  |
| 22 | `v22_formatacao_rf14.epub` | 2936 | ABRIR | Um capítulo com cada elemento do RF-14: h1–h6, b/i/strong/em, br, hr, ul/ol, blockquote, entidades, tag desconhecida, script, style, tabela e img. | Abre; formatação conforme RF-14: script/style descartados, texto de tag desconhecida aparece, tabela vira texto linear, img vira "[imagem]". O texto "NAO\_DEVE\_APARECER" nunca aparece. |  |
| 23 | `m01_sem_mimetype.epub` | 2869 | ABRIR | ZIP sem a entrada mimetype. | Abre (tolerância: o que importa é META-INF/container.xml). |  |
| 24 | `m02_mimetype_nao_primeiro.epub` | 2981 | ABRIR | mimetype presente, mas não é a primeira entrada. | Abre (tolerância). |  |
| 25 | `m03_mimetype_comprimido.epub` | 2983 | ABRIR | mimetype com compressão DEFLATE (a especificação exige STORED). | Abre (tolerância). |  |
| 26 | `m04_mimetype_conteudo_errado.epub` | 2977 | ABRIR | mimetype com conteúdo "application/zip\\n". | Abre (tolerância); no máximo registra aviso no log serial. |  |
| 27 | `r01_sem_container_xml.epub` | 2687 | REJEITAR | Falta META-INF/container.xml. | Rejeita com mensagem amigável e volta à biblioteca. Mensagem: "Não foi possível abrir este livro". | Opcional: procurar o único \*.opf do ZIP como recuperação. |
| 28 | `r02_container_opf_inexistente.epub` | 2983 | REJEITAR | container.xml aponta para OEBPS/nao\_existe.opf. | Rejeita com mensagem amigável. Mensagem: "Não foi possível abrir este livro". |  |
| 29 | `r03_container_xml_quebrado.epub` | 2930 | REJEITAR | container.xml truncado no meio de uma tag. | Rejeita com mensagem amigável. Mensagem: "Não foi possível abrir este livro". |  |
| 30 | `r04_opf_xml_quebrado.epub` | 3782 | REJEITAR | OPF com XML quebrado: truncado em 60% e com "\<\<" solto. | Rejeita com mensagem amigável (ou abre parcialmente se o parser recuperar o spine — nunca trava). Mensagem: "Não foi possível abrir este livro". |  |
| 31 | `r05_opf_sem_spine.epub` | 2960 | REJEITAR | OPF sem o elemento \<spine\>. | Rejeita com mensagem amigável. Mensagem: "Não foi possível abrir este livro". | Opcional: usar os itens XHTML do manifest na ordem como spine de recuperação. |
| 32 | `r06_spine_vazio.epub` | 2968 | REJEITAR | OPF com \<spine\> sem nenhum \<itemref\>. | Rejeita com mensagem amigável (livro sem conteúdo). Mensagem: "Não foi possível abrir este livro". |  |
| 33 | `r07_zip_truncado.epub` | 2796 | REJEITAR | EPUB válido cortado em 60% do tamanho (sem diretório central nem EOCD). | Rejeita com mensagem amigável. Mensagem: "Não foi possível abrir este livro". | Opcional: recuperar pelos cabeçalhos locais; nunca ler além do fim do arquivo. |
| 34 | `r08_zip_vazio.epub` | 22 | REJEITAR | ZIP vazio: apenas o registro EOCD (22 bytes), zero entradas. | Rejeita com mensagem amigável. Mensagem: "Não foi possível abrir este livro". |  |
| 35 | `r09_nao_e_zip.epub` | 630 | REJEITAR | Arquivo de texto renomeado para .epub. | Rejeita com mensagem amigável. Mensagem: "Não foi possível abrir este livro". |  |
| 36 | `r10_arquivo_zero_bytes.epub` | 0 | REJEITAR | Arquivo .epub com 0 byte. | Rejeita com mensagem amigável (RF-11/aceite de arquivo de 0 byte). Mensagem: "Não foi possível abrir este livro". |  |
| 37 | `r11_drm_adobe_adept.epub` | 8521 | REJEITAR | META-INF/encryption.xml (AES-128-CBC, KeyInfo Adobe ADEPT) + rights.xml; capítulos com bytes cifrados (aleatórios). | Rejeita com a mensagem de DRM (RF-20). Mensagem: "Livro protegido por DRM — não suportado". |  |
| 38 | `r12_zip_criptografado.epub` | 2060 | REJEITAR | Entradas com o bit 0 (criptografia PKWARE tradicional) ligado, inclusive container.xml; dados aleatórios. | Rejeita com mensagem amigável (criptografia ZIP não suportada). Mensagem: "Não foi possível abrir este livro". |  |
| 39 | `r13_diretorio_central_corrompido.epub` | 2981 | REJEITAR | Diretório central substituído por bytes aleatórios (EOCD intacto aponta para lixo). | Rejeita com mensagem amigável. Mensagem: "Não foi possível abrir este livro". | Opcional: recuperar pelos cabeçalhos locais (todos os locais estão íntegros). |
| 40 | `d01_spine_item_inexistente.epub` | 3860 | DEGRADADO | Spine com \<itemref idref="fantasma"/\> que não existe no manifest (entre o cap. 1 e o 2). | Abre; ignora o itemref inválido; os 3 capítulos reais aparecem. |  |
| 41 | `d02_manifest_arquivo_ausente.epub` | 3864 | DEGRADADO | Item do manifest/spine (capitulo99.xhtml) cujo arquivo não existe no ZIP. | Abre; o capítulo ausente vira página curta "capítulo indisponível" ou é pulado. |  |
| 42 | `d03_xhtml_mal_formado.epub` | 3495 | DEGRADADO | XHTML não bem-formado: tags cruzadas, fechamento errado, atributo sem aspas, \& solto, \</p\> órfão. | Abre o capítulo em modo tolerante, exibindo o texto legível; nunca trava. |  |
| 43 | `d04_xhtml_tags_nao_fechadas.epub` | 3679 | DEGRADADO | XHTML com \<p\>/\<div\>/\<span\> nunca fechados e arquivo terminando no meio de uma tag (\<p class="trunc). | Abre; exibe o texto até onde houver; fim do arquivo encerra o capítulo. |  |
| 44 | `d05_entidades_desconhecidas.epub` | 3468 | DEGRADADO | Entidades indefinidas (\&foo;, \&amp sem ;), numéricas inválidas (\&#xD800; \&#1114112; \&#0;) e nome de 300 letras. | Abre; entidade desconhecida aparece literal ou some; numérica inválida vira U+FFFD; sem estouro de buffer. |  |
| 45 | `d06_codificacao_declarada_errada.epub` | 3372 | DEGRADADO | Capítulo declara encoding="utf-8", mas os bytes estão em CP1252 (acentos e aspas tipográficas). | Abre; bytes inválidos em UTF-8 viram substituto visível (U+FFFD); nunca trava. | Opcional: heurística detecta CP1252 e transcodifica. |
| 46 | `d07_capitulo_zero_bytes.epub` | 3138 | DEGRADADO | Capítulo 2 com 0 byte. | Abre; capítulo vazio é pulado ou vira página em branco; caps. 1 e 3 normais. |  |
| 47 | `d08_paragrafo_gigante_3mb.epub` | 21204 | DEGRADADO | Capítulo com um único \<p\> de ~3 MB descomprimidos (poucos KB no ZIP); sem quebras de parágrafo. | Abre; pagina em streaming sem carregar o capítulo na RAM (RNF-02); pode ser lento; nunca falta memória. | ABRIR normalmente (RNF-06: capítulos de vários MB devem funcionar, só mais devagar). |
| 48 | `d09_aninhamento_profundo_20000.epub` | 3864 | DEGRADADO | 20.000 \<div\> aninhados + 5.000 \<span\> aninhados dentro de um \<p\>. | Abre; limite de profundidade do parser achata o excesso (sem recursão ilimitada / estouro de pilha). |  |
| 49 | `d10_atributo_gigante_64k.epub` | 3687 | DEGRADADO | img com src="data:..." de 64 KB e atributo style de 16 KB (como os data: dos feeds do Gutenberg [F55]). | Abre; atributo além do limite é truncado/ignorado sem alocar o valor inteiro; img vira "[imagem]". | ABRIR normalmente (o texto do capítulo é íntegro). |
| 50 | `d11_crc_errado.epub` | 3851 | DEGRADADO | CRC-32 declarado do capítulo 2 está errado (dados íntegros). | Abre; o capítulo 2 é exibido com aviso ou substituído por "capítulo corrompido"; os demais normais. |  |
| 51 | `d12_zip_bomb_30mb.epub` | 33716 | DEGRADADO | Capítulo 2 com 30 MB descomprimidos em ~30 KB (razão ~1000:1) — proteção contra zip bomb. | Abre; o capítulo 2 é recusado pelo limite de tamanho/razão e vira "capítulo grande demais"; demais normais. |  |
| 52 | `d13_metodo_compressao_desconhecido.epub` | 3836 | DEGRADADO | Capítulo 2 com método de compressão 14 (LZMA) e dados aleatórios. | Abre; o capítulo 2 vira "capítulo indisponível" (método não suportado); demais normais. |  |
| 53 | `d14_path_traversal.epub` | 5102 | DEGRADADO | Entradas "../../evil.xhtml", "/absoluto.xhtml", "..\\..\\windows.xhtml", "OEBPS/../../fora.xhtml"; manifest/spine referenciam ../../evil.xhtml e ../../fora.xhtml. | Abre os 3 capítulos normais; itens que escapam da raiz do container são ignorados; nada é gravado fora da pasta do livro/cache. O texto "ESTE TEXTO NAO DEVERIA APARECER" nunca aparece. |  |
| 54 | `d15_tamanho_declarado_mentiroso.epub` | 4509 | DEGRADADO | Capítulo 2 declara 100 bytes descomprimidos, mas o DEFLATE produz ~50 KB (CRC é o dos dados reais). | Abre; o leitor nunca escreve além do tamanho declarado/buffer; capítulo 2 truncado ou "corrompido". |  |
| 55 | `v23_nome_entrada_gigante.epub` | 123094 | ABRIR | Entrada extra (não referenciada) com nome de 60.000 bytes. | Abre; o nome gigante é ignorado/truncado sem estourar buffer de nome. |  |
| 56 | `v24_ancoras_em_titulos.epub` | 4790 | ABRIR | Estilo Project Gutenberg: capa só com \<img\> no 1º item do spine; vários capítulos por arquivo; arquivo que começa no meio de um capítulo; âncoras do NCX em \<h4 id\>, \<h2\>\<a id\>\</a\>, \<a id\> antes do \<h2\> e \<span id\> dentro do \<h2\>, com o número do capítulo num \<h5\> logo antes do título. | Abre; a página da capa mostra a capa (nunca "[imagem]" sozinho); cada entrada do sumário abre a página que COMEÇA no título do capítulo (com o \<h5\> do número, se houver). |  |
| 57 | `v25_ilustracoes_no_texto.epub` | 25845 | ABRIR | Ilustrações no texto (issue #45), capítulo em subpasta com src relativo (../imagens/): JPEG largo com \<figcaption\>, JPEG pequeno no meio do parágrafo, JPEG mais alto que a página, PNG com \<figcaption\>, GIF, SVG, imagem ausente do ZIP, JPEG que declara 20000x20000 e JPEG truncado; a mesma imagem duas vezes. | Abre; com Ilustrações: sim, JPEG e PNG aparecem na largura do texto (a pequena no máximo 2x; a alta reduzida até caber) com a legenda embaixo; GIF, SVG, ausente e gigante ficam "[imagem: …]"; a truncada vira um quadro com a legenda; nada trava. Com Ilustrações: não, igual à versão 1.0.0. |  |
| 58 | `d16_nav_quebrado.epub` | 3766 | DEGRADADO | EPUB 3 cujo nav.xhtml tem XML quebrado e links para arquivos inexistentes (sem NCX). | Abre; sumário cai para a lista de itens do spine (RF-17). |  |
| 59 | `d17_ncx_quebrado.epub` | 3911 | DEGRADADO | EPUB 2 com toc.ncx truncado (XML quebrado). | Abre; sumário cai para a lista de itens do spine (RF-17). |  |
| 60 | `d18_capa_corrompida.epub` | 10578 | DEGRADADO | Capa PNG com IDAT corrompido (CRC do chunk errado) e capa.xhtml normal. | Abre; capa vira marcador/placeholder; texto normal. |  |
| 61 | `d19_imagem_dimensao_absurda.epub` | 3254 | DEGRADADO | Capa PNG cujo IHDR declara 30000x30000 px e JPEG cujo SOF0 declara 65000x65000 px (dados minúsculos). | Abre; o decodificador recusa pela dimensão ANTES de alocar; imagem vira "[imagem]"/placeholder. |  |

## Cobertura do corpus mínimo do RNF-06

| Item do RNF-06 | Caso(s) |
|---|---|
| ZIP truncado | r07 |
| CRC errado | d11 |
| Sem `container.xml` | r01 |
| OPF sem spine | r05, r06 |
| XHTML mal formado | d03, d04, d05 |
| Capítulo vazio | d07 |
| Capítulo de vários MB | d08, d12 |
| Codificação declarada errada | d06, v17 |
| DRM | r11 (e v21 como falso positivo a evitar) |
| Atributo gigante | d10 |
| Aninhamento profundo | d09 |
| Zip bomb / razão de compressão | d12, d15 |

Hashes SHA-256 de cada arquivo estão em `manifest.json` (campo `sha256`).
