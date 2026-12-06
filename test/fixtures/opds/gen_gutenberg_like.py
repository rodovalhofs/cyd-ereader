"""Gera as fixtures sintéticas de test/fixtures/opds/gutenberg_like/.

Feeds OPDS 1.x escritos para o projeto, com a MESMA estrutura e as mesmas armadilhas dos feeds do Project
Gutenberg (namespaces, miniaturas data: de ~1,8 KB em atributos, paginação next/previous/first, links
relativos, título com quebra de linha, autor só no <content>, edições .epub.noimages / .epub.images / TXT,
resumo em XHTML longo). Nada foi copiado do Gutenberg: IDs, resumos, contagens e o host (example.org,
reservado pela RFC 2606) são inventados; títulos e autores são de obras em domínio público.

Uso: python -I test/fixtures/opds/gen_gutenberg_like.py   (determinístico; só biblioteca padrão)
"""
import base64
import hashlib
import os

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "gutenberg_like")
HOST = "https://www.example.org"
NS = ('xmlns="http://www.w3.org/2005/Atom" xmlns:opds="http://opds-spec.org/2010/catalog" '
      'xmlns:dcterms="http://purl.org/dc/terms/" xmlns:opensearch="http://a9.com/-/spec/opensearch/1.1/" '
      'xmlns:relevance="http://a9.com/-/opensearch/extensions/relevance/1.0/"')
NOW = "2026-12-05T12:00:00Z"
NAV = "application/atom+xml;profile=opds-catalog"

PAGE1 = [
    ("Memórias de um Sargento de Milícias", "Manuel Antônio de Almeida"),
    ("Dom Casmurro", "Machado de Assis"),
    ("O Ateneu", "Raul Pompeia"),
    ("Os Lusíadas", "Luís de Camões"),
    ("Memórias Póstumas de Brás Cubas", "Machado de Assis"),
    ("Iracema\n", "José de Alencar"),  # quebra de linha dentro do título (armadilha)
    ("Os Maias: episódios da vida romântica", "Eça de Queirós"),
    ("O Primo Basílio", "Eça de Queirós"),
    ("Triste Fim de Policarpo Quaresma", "Lima Barreto"),
    ("O Cortiço", "Aluísio Azevedo"),
    ("Quincas Borba", "Machado de Assis"),
    ("O Guarani", "José de Alencar"),
    ("A Cidade e as Serras", "Eça de Queirós"),
    ("Viagens na Minha Terra", "Almeida Garrett"),
    ("Amor de Perdição", "Camilo Castelo Branco"),
    ("As Pupilas do Senhor Reitor", "Júlio Dinis"),
    ("A Moreninha", "Joaquim Manuel de Macedo"),
    ("Senhora", "José de Alencar"),
    ("Helena", "Machado de Assis"),
    ("Eurico, o Presbítero", "Alexandre Herculano"),
    ("Sonetos", "Antero de Quental"),
    ("Primeiros Cantos", "Gonçalves Dias"),
    ("Espumas Flutuantes", "Castro Alves"),
    ("A Escrava Isaura", "Bernardo Guimarães"),
    ("O Mulato", "Aluísio Azevedo"),
]
PAGE2 = [
    ("Iaiá Garcia", "Machado de Assis"),
    ("Esaú e Jacó", "Machado de Assis"),
    ("Memorial de Aires", "Machado de Assis"),
    ("Lucíola", "José de Alencar"),
    ("Ubirajara", "José de Alencar"),
    ("O Crime do Padre Amaro", "Eça de Queirós"),
    ("A Relíquia", "Eça de Queirós"),
    ("O Mandarim", "Eça de Queirós"),
    ("Recordações do Escrivão Isaías Caminha", "Lima Barreto"),
    ("Casa de Pensão", "Aluísio Azevedo"),
    ("Frei Luís de Sousa", "Almeida Garrett"),
    ("A Queda dum Anjo", "Camilo Castelo Branco"),
    ("Uma Família Inglesa", "Júlio Dinis"),
    ("O Seminarista", "Bernardo Guimarães"),
    ("Poesias", "Olavo Bilac"),
    ("Broquéis", "Cruz e Sousa"),
    ("Os Escravos", "Castro Alves"),
    ("Lendas e Narrativas", "Alexandre Herculano"),
    ("O Bobo", "Alexandre Herculano"),
    ("Cinco Minutos", "José de Alencar"),
    ("A Mão e a Luva", "Machado de Assis"),
    ("Papéis Avulsos", "Machado de Assis"),
    ("Várias Histórias", "Machado de Assis"),
    ("Histórias sem Data", "Machado de Assis"),
    ("Claridades do Sul", "Gomes Leal"),
]
FIRST_ID = 90001  # IDs inventados


def esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def fake_png(seed, size=1350):
    """Base64 de bytes pseudoaleatórios com cabeçalho PNG: só o tamanho importa (~1,8 KB no atributo)."""
    data = b"\x89PNG\r\n\x1a\n"
    h = seed.encode()
    while len(data) < size:
        h = hashlib.sha256(h).digest()
        data += h
    return base64.b64encode(data[:size]).decode()


def head(title, self_href, extra_links=""):
    return (f'<?xml version="1.0" encoding="utf-8"?>\n<feed {NS}>\n'
            f"<id>{HOST}{esc(self_href)}</id>\n<updated>{NOW}</updated>\n<title>{esc(title)}</title>\n"
            "<subtitle>Catálogo sintético para testes.</subtitle>\n"
            f"<author>\n<name>Catálogo de Exemplo</name>\n<uri>{HOST}</uri>\n</author>\n"
            f"<icon>{HOST}/favicon.ico</icon>\n"
            f'<link rel="search" type="application/opensearchdescription+xml" title="Busca" href="{HOST}/catalog/osd-books.xml"/>\n'
            f'<link rel="self" title="Esta página" type="{NAV}" href="{esc(self_href)}"/>\n'
            f'<link rel="alternate" type="text/html" title="Página HTML" href="{esc(self_href.replace(".opds", ""))}"/>\n'
            f'<link rel="start" title="Início" type="{NAV}" href="/ebooks.opds/"/>\n'
            f"{extra_links}"
            "<opensearch:itemsPerPage>25</opensearch:itemsPerPage>\n<opensearch:startIndex>1</opensearch:startIndex>\n")


def nav_entry(title, content, href, seed):
    return (f"<entry>\n<updated>{NOW}</updated>\n<id>{HOST}{esc(href)}</id>\n<title>{esc(title)}</title>\n"
            f'<content type="text">{esc(content)}</content>\n'
            f'<link type="{NAV}" rel="subsection" href="{esc(href)}"/>\n'
            f'<link type="image/png" rel="http://opds-spec.org/image/thumbnail" href="data:image/png;base64,{fake_png(seed)}"/>\n'
            "</entry>\n")


def root():
    out = head("Catálogo de Exemplo", "/ebooks.opds/")
    out += nav_entry("Popular", "Os mais baixados.", "/ebooks/search.opds/?sort_order=downloads", "pop")
    out += nav_entry("Latest", "Os mais recentes.", "/ebooks/search.opds/?sort_order=release_date", "new")
    out += nav_entry("Random", "Sorteados.", "/ebooks/search.opds/?sort_order=random", "rnd")
    return out + "</feed>\n"


def search(page):
    books = PAGE1 if page == 1 else PAGE2
    start = 1 if page == 1 else 26
    q = "/ebooks/search.opds/?query=l.pt"
    links = ""
    if page == 2:
        links += f'<link rel="first" title="Primeira" type="{NAV}" href="{esc(q)}"/>\n'
        links += f'<link rel="previous" title="Anterior" type="{NAV}" href="{esc(q)}"/>\n'
    links += f'<link rel="next" title="Próxima" type="{NAV}" href="{esc(q)}&amp;start_index={start + 25}"/>\n'
    self_href = q if page == 1 else f"{q}&start_index={start}"
    out = head("Books:  Language: Portuguese ", self_href, links)  # espaços duplos e no fim (armadilha)
    for i, (title, author) in enumerate(books):
        book_id = FIRST_ID + start - 1 + i
        out += nav_entry(f"{title} (Portuguese)", author, f"/ebooks/{book_id}.opds", f"b{book_id}")
    return out + "</feed>\n"


SUMMARY = (
    "<p>Resumo: texto inventado para os testes do cyd-ereader. Um narrador já maduro tenta juntar as duas "
    "pontas da vida contando a infância, o seminário e o casamento; a dúvida que move a história nunca se "
    "resolve, e cada leitor sai com a sua versão. Este parágrafo é longo de propósito, para passar do teto "
    "de resumo do aparelho e obrigar o corte com reticências em fronteira de UTF-8: ação, coração, "
    "inquietação, emoção, razão e solidão.</p>\n")


def book_entry(edition_note, entry_id, acquisitions):
    acq = "".join(
        f'<link type="{t}" rel="http://opds-spec.org/acquisition" title="{esc(label)}" length="{n}" href="{HOST}/ebooks/{suffix}"/>\n'
        for t, label, n, suffix in acquisitions)
    return (
        f"<entry>\n<updated>{NOW}</updated>\n<title>Dom Casmurro</title>\n"
        '<content type="xhtml">\n<div xmlns="http://www.w3.org/1999/xhtml">\n'
        f"<p>{edition_note}</p>\n<p>\nTítulo:\nDom Casmurro\n</p>\n"
        '<p>\nNota:\nVer também: https:<a href="//example.org/dom-casmurro">//example.org/dom-casmurro</a>\n</p>\n'
        "<p>\nCréditos:\nPreparado para testes &amp; nada mais.<br />Segunda linha dos créditos.\n</p>\n"
        f"{SUMMARY}<p>Autor: Machado de Assis, 1839-1908</p>\n<p>Idioma: Português</p>\n</div>\n</content>\n"
        f"<id>urn:exemplo:{entry_id}</id>\n<published>2020-01-01T00:00:00+00:00</published>\n"
        "<rights>Domínio público.</rights>\n<author>\n<name>Machado de Assis</name>\n</author>\n"
        '<category scheme="http://purl.org/dc/terms/LCSH" term="Ficção brasileira"/>\n'
        "<dcterms:language>pt</dcterms:language>\n<relevance:score>1</relevance:score>\n"
        f"{acq}"
        f'<link type="image/jpeg" rel="http://opds-spec.org/image" href="{HOST}/cache/90002/capa.medium.jpg"/>\n'
        f'<link type="image/jpeg" rel="http://opds-spec.org/image/thumbnail" href="{HOST}/cache/90002/capa.small.jpg"/>\n'
        f'<link type="{NAV}" rel="related" href="/ebooks/author/7001.opds" title="Do mesmo autor…"/>\n'
        f'<link type="{NAV}" rel="related" href="/ebooks/subject/7002.opds" title="Do mesmo assunto…"/>\n'
        "</entry>\n")


def book():
    out = head("Dom Casmurro by Machado de Assis", "/ebooks/90002.opds")
    out += book_entry("Esta edição não tem imagens.", "90002:2", [
        ("application/epub+zip", "EPUB (leitores antigos, sem imagens)", 230411, "90002.epub.noimages"),
        ("application/x-mobipocket-ebook", "Kindle (sem imagens)", 351002, "90002.kindle.noimages"),
    ])
    out += book_entry("Esta edição tem imagens.", "90002:3", [
        ("application/epub+zip", "EPUB3", 225118, "90002.epub3.images"),
        ("text/plain; charset=utf-8", "Texto puro", 412345, "90002.txt.utf-8"),
        ("application/epub+zip", "EPUB (leitores antigos)", 231007, "90002.epub.images"),
        ("application/x-mobipocket-ebook", "Kindle", 360123, "90002.kf8.images"),
    ])
    return out + "</feed>\n"


def headers(length):
    return ("HTTP/1.1 200 OK\r\ndate: Sat, 05 Dec 2026 12:00:00 GMT\r\nserver: exemplo\r\n"
            "strict-transport-security: max-age=7776000; includeSubDomains\r\n"
            "content-type: application/atom+xml; charset=UTF-8\r\naccess-control-allow-origin: *\r\n"
            "vary: Accept-Language\r\ncache-control: no-cache, must-revalidate\r\n"
            f"content-length: {length}\r\nx-backend: exemplo1\r\n\r\n")


def chunked(body):
    """Resposta inteira com Transfer-Encoding: chunked, extensão de chunk, hex misto e trailer."""
    out = ("HTTP/1.1 200 OK\r\ncontent-type: application/atom+xml; charset=UTF-8\r\n"
           "Transfer-Encoding: chunked\r\n\r\n").encode()
    sizes = [1, 999, 4096, 7]
    i = k = 0
    while i < len(body):
        n = sizes[k % len(sizes)]
        part = body[i:i + n]
        ext = ";nome=\"valor;x\"" if k == 1 else ""
        size = f"{len(part):x}".upper() if k % 2 else f"{len(part):04x}"
        out += f"{size}{ext}\r\n".encode() + part + b"\r\n"
        i += n
        k += 1
    return out + b"0\r\nX-Trailer: fim\r\n\r\n"


def main():
    os.makedirs(OUT, exist_ok=True)
    feeds = {"root": root(), "search_pt_p1": search(1), "search_pt_p2": search(2), "book_90002": book()}
    for name, text in feeds.items():
        body = text.encode("utf-8")
        with open(os.path.join(OUT, name + ".xml"), "wb") as f:
            f.write(body)
        with open(os.path.join(OUT, name + ".headers.txt"), "wb") as f:
            f.write(headers(len(body)).encode())
    with open(os.path.join(OUT, "search_pt_p2.chunked.http"), "wb") as f:
        f.write(chunked(feeds["search_pt_p2"].encode("utf-8")))


if __name__ == "__main__":
    main()
