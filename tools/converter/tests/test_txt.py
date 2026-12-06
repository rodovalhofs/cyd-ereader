"""TXT: detecção de codificação (ADR-0005 §7) e saída UTF-8 sem BOM com quebras \n (ADR-0008 §3)."""
import pytest

from cydconvert.textenc import convert_txt

TXT = "txt"


def read(fixtures, name):
    return (fixtures / TXT / name).read_bytes()


def master(fixtures):
    return read(fixtures, "pt_conto_utf8.txt")


@pytest.mark.parametrize(
    "name,encoding",
    [
        ("pt_conto_utf8.txt", "utf-8"),
        ("pt_conto_utf8_bom.txt", "utf-8"),
        ("pt_conto_utf8_crlf.txt", "utf-8"),
        ("pt_conto_utf8_cr.txt", "utf-8"),
        ("pt_conto_cp1252.txt", "cp1252"),
    ],
)
def test_variants_of_the_master_text_become_the_master(fixtures, name, encoding):
    result = convert_txt(read(fixtures, name))
    assert result.data == master(fixtures)
    assert result.encoding == encoding


def test_iso8859_1_is_transcoded_without_replacement_chars(fixtures):
    result = convert_txt(read(fixtures, "pt_conto_iso8859-1.txt"))
    text = result.data.decode("utf-8")
    assert "�" not in text
    assert "estação de Piraquara" in text
    assert result.encoding == "iso-8859-1"


def test_output_never_has_bom_or_cr(fixtures):
    for name in ("pt_conto_utf8_bom.txt", "pt_conto_utf8_crlf.txt", "pt_conto_utf8_cr.txt"):
        data = convert_txt(read(fixtures, name)).data
        assert not data.startswith(b"\xef\xbb\xbf")
        assert b"\r" not in data


def test_invalid_utf8_becomes_replacement_chars_per_unicode_practice(fixtures):
    result = convert_txt(read(fixtures, "utf8_invalido.txt"))
    assert result.data == read(fixtures, "utf8_invalido.esperado.txt")
    assert result.encoding == "utf-8"


def test_accidental_utf8_pair_in_cp1252_does_not_decide_the_file():
    # "IRMÃ”" em CP1252 = C3 94: par UTF-8 válido por acaso; o resto é CP1252 legítimo.
    raw = "IRMÃ” disse: não, não e não. Ação, coração, emoção.".encode("cp1252")
    result = convert_txt(raw)
    assert result.encoding == "cp1252"
    assert result.data.decode("utf-8") == "IRMÃ” disse: não, não e não. Ação, coração, emoção."


def test_cp1252_undefined_bytes_become_replacement_like_the_device():
    raw = b"caf\xe9 \x81 \x8d fim " + "ação".encode("cp1252") * 5
    text = convert_txt(raw).data.decode("utf-8")
    assert text.startswith("café � � fim ")


def test_empty_and_whitespace_only_files_are_flagged_empty(fixtures):
    assert convert_txt(read(fixtures, "vazio.txt")).empty
    assert convert_txt(read(fixtures, "so_espacos.txt")).empty
    assert not convert_txt(master(fixtures)).empty


GUTENBERG = (
    "The Project Gutenberg eBook of Dom Casmurro\r\n"
    "Author: Machado de Assis\r\n\r\n"
    "*** START OF THE PROJECT GUTENBERG EBOOK DOM CASMURRO ***\r\n\r\n"
    "Uma noite destas, vindo da cidade para o Engenho Novo.\r\n\r\n"
    "*** END OF THE PROJECT GUTENBERG EBOOK DOM CASMURRO ***\r\n"
    "Updated editions will replace the previous one.\r\n"
).encode("utf-8")


def test_gutenberg_header_and_footer_are_kept_by_default():
    text = convert_txt(GUTENBERG).data.decode("utf-8")
    assert "START OF THE PROJECT GUTENBERG" in text
    assert "Updated editions" in text


def test_gutenberg_header_and_footer_are_stripped_on_request():
    result = convert_txt(GUTENBERG, strip_gutenberg=True)
    assert result.data == b"Uma noite destas, vindo da cidade para o Engenho Novo.\n"
    assert result.author == "Machado de Assis"


def test_strip_gutenberg_without_markers_changes_nothing(fixtures):
    assert convert_txt(master(fixtures), strip_gutenberg=True).data == master(fixtures)
