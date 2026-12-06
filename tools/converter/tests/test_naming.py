"""Nomes seguros para FAT32 e caminho do aparelho ≤ 159 bytes (kPathMax = 160 com o NUL; ADR-0012)."""
from pathlib import PurePosixPath

import pytest

from cydconvert.naming import DEVICE_PATH_MAX, book_path, safe_component, unique_path


def device_bytes(rel: PurePosixPath) -> int:
    return len(("/books/" + rel.as_posix()).encode("utf-8"))


@pytest.mark.parametrize(
    "raw,expected",
    [
        ("Dom Casmurro", "Dom Casmurro"),
        ("Memórias Póstumas de Brás Cubas", "Memórias Póstumas de Brás Cubas"),
        ("Título: subtítulo", "Título - subtítulo"),
        ('a<b>c"d|e?f*g/h\\i',"abc'd-efg-h-i"),
        ("  espaços   demais  ", "espaços demais"),
        ("fim com ponto...", "fim com ponto"),
        (".oculto", "oculto"),
        ("tab\tcontrole\x01", "tab controle"),
        ("CON", "CON_"),
        ("lpt1", "lpt1_"),
        ("", "livro"),
        ("???", "livro"),
    ],
)
def test_safe_component(raw, expected):
    assert safe_component(raw) == expected


def test_ascii_names_strip_accents():
    assert safe_component("Coração Ação — ñ", ascii_names=True) == "Coracao Acao - n"


def test_nfd_names_are_normalized_to_nfc():
    assert safe_component("Coração") == "Coração"


def test_book_path_keeps_collections_and_extension():
    rel = book_path(["Machado", "Romances"], "Dom Casmurro", ".epub")
    assert rel == PurePosixPath("Machado/Romances/Dom Casmurro.epub")


def test_long_names_fit_the_device_path_limit_without_breaking_utf8():
    rel = book_path(["Coleção " * 10], "ç" * 300, ".epub")
    assert device_bytes(rel) <= DEVICE_PATH_MAX
    assert rel.name.endswith(".epub")
    rel.as_posix().encode("utf-8").decode("utf-8")
    assert rel.name.startswith("ççç")


def test_deep_collections_are_shortened_to_fit():
    rel = book_path(["Uma coleção com nome bem comprido"] * 4, "Livro com título razoável", ".txt")
    assert device_bytes(rel) <= DEVICE_PATH_MAX
    assert len(rel.parts) == 5
    assert rel.name.startswith("Livro com")


def test_more_than_four_levels_are_folded_into_the_fourth():
    rel = book_path(["a", "b", "c", "d", "e", "f"], "x", ".txt")
    assert rel == PurePosixPath("a/b/c/d - e - f/x.txt")


def test_unique_path_resolves_case_insensitive_collisions():
    taken = set()
    first = unique_path(PurePosixPath("Col/Livro.epub"), taken)
    second = unique_path(PurePosixPath("col/LIVRO.epub"), taken)
    assert first == PurePosixPath("Col/Livro.epub")
    assert second == PurePosixPath("col/LIVRO (2).epub")
    assert device_bytes(second) <= DEVICE_PATH_MAX
