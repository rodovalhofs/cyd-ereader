"""EPUB → EPUB otimizado (ADR-0008 §2) sobre o corpus de 59 casos (test/fixtures/epub)."""
import json

import pytest

from cydconvert import cover as cover_mod
from cydconvert.epub import BookError, BookSkipped, EpubOptions, optimize_epub
from epubcheck import jpeg_info, validate_epub
from conftest import FIXTURES

EPUB_DIR = FIXTURES / "epub"
CASES = json.loads((EPUB_DIR / "manifest.json").read_text(encoding="utf-8"))["casos"]
BY_NAME = {c["arquivo"]: c for c in CASES}

# Casos REJEITAR que o conversor deve consertar (ADR-0008 §2: "corrigindo os erros comuns que o
# aparelho rejeitaria"): há um único OPF íntegro no ZIP, ou o spine some mas o manifest está lá.
RECOVERED = {
    "r01_sem_container_xml.epub", "r02_container_opf_inexistente.epub",
    "r03_container_xml_quebrado.epub", "r05_opf_sem_spine.epub", "r06_spine_vazio.epub",
}
UNREADABLE = {
    "r07_zip_truncado.epub", "r08_zip_vazio.epub", "r09_nao_e_zip.epub", "r10_arquivo_zero_bytes.epub",
    "r12_zip_criptografado.epub", "r13_diretorio_central_corrompido.epub",
}


def optimize(name, **kw):
    return optimize_epub((EPUB_DIR / name).read_bytes(), name, EpubOptions(**kw))


@pytest.mark.parametrize("case", CASES, ids=[c["arquivo"] for c in CASES])
def test_every_corpus_case_converts_or_is_refused_with_a_reason(case):
    name = case["arquivo"]
    try:
        result = optimize(name)
    except (BookSkipped, BookError) as exc:
        assert str(exc).strip(), "motivo obrigatório"
        assert case["categoria"] == "REJEITAR", f"{name} deveria converter: {exc}"
        assert name not in RECOVERED, f"{name} deveria ser recuperado: {exc}"
        return
    epub = validate_epub(result.data)
    assert name not in UNREADABLE and name != "r11_drm_adobe_adept.epub"
    if case["texto_proibido"]:
        for entry in epub.zf.namelist():
            assert case["texto_proibido"].encode() not in epub.read(entry)
    assert "�" not in epub.text() or name in {"d05_entidades_desconhecidas.epub"}


@pytest.mark.parametrize("name", sorted(UNREADABLE))
def test_unreadable_files_are_errors(name):
    with pytest.raises(BookError):
        optimize(name)


def test_drm_is_skipped_with_the_device_message_and_never_decrypted():
    with pytest.raises(BookSkipped, match="DRM"):
        optimize("r11_drm_adobe_adept.epub")


def test_font_obfuscation_is_not_drm_and_fonts_are_dropped():
    epub = validate_epub(optimize("v21_ofuscacao_fonte_idpf.epub").data)
    assert "META-INF/encryption.xml" not in epub.zf.namelist()


def test_source_version_is_kept_with_its_toc_kind():
    epub2 = validate_epub(optimize("v01_epub2_ncx.epub").data)
    epub3 = validate_epub(optimize("v02_epub3_nav.epub").data)
    assert epub2.version.startswith("2") and len(epub2.toc_targets) == 3
    assert epub3.version.startswith("3") and len(epub3.toc_targets) == 3


def test_nested_toc_survives():
    epub = validate_epub(optimize("v06_epub3_sumario_aninhado_12cap.epub").data)
    assert len(epub.toc_targets) >= 12
    assert len(epub.spine) == 12


@pytest.mark.parametrize("name", ["v04_epub3_capa_png.epub", "v05_epub2_capa_jpeg.epub"])
def test_cover_becomes_small_baseline_jpeg(name):
    epub = validate_epub(optimize(name).data)
    assert epub.cover, "capa mantida"
    w, h, progressive = jpeg_info(epub.read(epub.cover))
    assert not progressive
    assert w <= 120 and h <= 160


def test_cover_size_is_configurable():
    epub = validate_epub(optimize("v04_epub3_capa_png.epub", cover_size=(24, 32)).data)
    w, h, _ = jpeg_info(epub.read(epub.cover))
    assert w <= 24 and h <= 32


def test_image_only_cover_page_leaves_the_spine():
    epub = validate_epub(optimize("v04_epub3_capa_png.epub").data)
    assert len(epub.spine) == 2


@pytest.mark.parametrize("name", ["d18_capa_corrompida.epub", "d19_imagem_dimensao_absurda.epub"])
def test_broken_or_absurd_cover_is_dropped_with_a_warning(name):
    result = optimize(name)
    epub = validate_epub(result.data)
    assert epub.cover is None
    assert any("capa" in w for w in result.warnings)


def test_without_pillow_images_are_removed_with_a_warning(monkeypatch):
    monkeypatch.setattr(cover_mod, "Image", None)
    result = optimize("v04_epub3_capa_png.epub")
    assert validate_epub(result.data).cover is None
    assert any("Pillow" in w for w in result.warnings)


def test_supported_formatting_is_kept_and_the_rest_is_stripped():
    epub = validate_epub(optimize("v22_formatacao_rf14.epub").data)
    xhtml = epub.read(epub.spine[0]).decode("utf-8")
    for tag in ("<h1", "<h6", "<b>", "<i>", "<strong>", "<em>", "<br/>", "<hr/>", "<ul>", "<ol>",
                "<li>", "<blockquote>"):
        assert tag in xhtml, tag
    for gone in ("<script", "<style", "<img", "<desconhecida", "<table", "style="):
        assert gone not in xhtml, gone
    text = epub.text()
    assert "Texto dentro de tag desconhecida deve aparecer." in text
    assert "[imagem: ilustração]" in text
    assert "célula 1" in text and "célula 2" in text
    assert "& < > \" é ç — …" in text
    assert "para­le­le" in text


@pytest.mark.parametrize("name", ["v17_xhtml_latin1_declarado.epub", "d06_codificacao_declarada_errada.epub"])
def test_wrongly_or_legacy_encoded_chapters_become_utf8(name):
    result = optimize(name)
    text = validate_epub(result.data).text()
    assert "�" not in text
    assert "ção" in text or "ão" in text


def test_giant_paragraph_is_split_into_chapters_within_the_limit():
    result = optimize("d08_paragrafo_gigante_3mb.epub", max_chapter_bytes=256 * 1024)
    epub = validate_epub(result.data)
    assert len(epub.spine) > 10
    for href in epub.spine:
        assert epub.zf.getinfo(href).file_size <= 256 * 1024 + 2048
    assert sum(len(epub.read(h)) for h in epub.spine) > 3_000_000


def test_zip_bomb_chapter_is_dropped_but_the_book_converts():
    result = optimize("d12_zip_bomb_30mb.epub")
    epub = validate_epub(result.data)
    assert len(epub.spine) == 2
    assert any("grande demais" in w for w in result.warnings)


def test_missing_or_broken_chapters_are_reported():
    for name in ("d02_manifest_arquivo_ausente.epub", "d11_crc_errado.epub",
                 "d13_metodo_compressao_desconhecido.epub", "d07_capitulo_zero_bytes.epub"):
        result = optimize(name)
        assert len(validate_epub(result.data).spine) >= 2
        assert result.warnings, name


def test_deep_nesting_is_flattened():
    epub = validate_epub(optimize("d09_aninhamento_profundo_20000.epub").data)
    for href in epub.spine:
        depth = max_depth(epub.read(href))
        assert depth <= 40


def max_depth(xml: bytes) -> int:
    from xml.etree import ElementTree as ET
    best, stack = 0, [(ET.fromstring(xml), 1)]
    while stack:
        el, d = stack.pop()
        best = max(best, d)
        stack.extend((c, d + 1) for c in el)
    return best


def test_metadata_is_reported_and_missing_title_comes_from_the_file_name():
    full = optimize("v01_epub2_ncx.epub")
    assert full.title and full.authors
    bare = optimize("v18_sem_metadados.epub")
    assert bare.title == "v18_sem_metadados"
    assert bare.authors == []


def test_output_is_deterministic():
    assert optimize("v06_epub3_sumario_aninhado_12cap.epub").data == \
        optimize("v06_epub3_sumario_aninhado_12cap.epub").data


def test_loose_inline_text_in_containers_is_wrapped_in_paragraphs():
    from xml.etree import ElementTree as ET
    from cydconvert.epub import html_to_epub
    html = b"<body>Solto <b>negrito</b><p>par</p>mais<blockquote>cit <i>x</i></blockquote><div> </div></body>"
    epub = validate_epub(html_to_epub(html, "solto.html").data)
    body = ET.fromstring(epub.read(epub.spine[0])).find("{http://www.w3.org/1999/xhtml}body")
    assert not (body.text or "").strip()
    assert [c.tag.split("}")[1] for c in body] == ["p", "p", "p", "blockquote", "div"]
    assert [c.tag.split("}")[1] for c in body[3]] == ["p"]
    assert ["".join(c.itertext()).strip() for c in body] == ["Solto negrito", "par", "mais", "cit x", ""]


def test_random_byte_corruption_never_crashes():
    """Mutação determinística de bytes: o resultado é EPUB válido ou recusa com motivo, nunca exceção crua."""
    import random
    rng = random.Random(1234)
    base = (EPUB_DIR / "v06_epub3_sumario_aninhado_12cap.epub").read_bytes()
    for _ in range(150):
        data = bytearray(base)
        for _ in range(rng.randint(1, 20)):
            data[rng.randrange(len(data))] = rng.randrange(256)
        try:
            validate_epub(optimize_epub(bytes(data), "fuzz.epub").data)
        except (BookSkipped, BookError) as exc:
            assert str(exc)


def test_random_markup_always_becomes_well_formed_xhtml():
    import random
    from cydconvert.epub import html_to_epub
    rng = random.Random(99)
    tokens = ["<p>", "</p>", "<div>", "</div>", "<b>", "</i>", "<i>", "<li>", "<ul>", "</ul>", "<a href='#x'>",
              "<a id='x'>", "</a>", "<h2>", "</h2>", "<br>", "<hr>", "&", "&amp", "&#0;", "&#x110000;", "<",
              ">", "<!--", "-->", "<script>", "</script>", "<img alt='a'>", "<table><td>", "texto ", "ção ",
              "<blockquote>", "</blockquote>", "<span style='font-style:italic'>", "</span>", "\x00", "\x0b"]
    for _ in range(200):
        html = "".join(rng.choice(tokens) for _ in range(rng.randint(1, 80))) + " fim"
        try:
            validate_epub(html_to_epub(html.encode("utf-8"), "r.html").data)
        except BookError as exc:
            assert "sem texto" in str(exc)
