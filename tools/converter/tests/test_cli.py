"""Lote pela linha de comando: coleções, relatório, idempotência, --dry-run, --force (RF-28 a RF-32)."""
import json
import zipfile
from pathlib import Path

import pytest

from cydconvert.cli import main
from conftest import FIXTURES
from epubcheck import validate_epub

EPUB = FIXTURES / "epub"
TXT = FIXTURES / "txt"


def put(root: Path, rel: str, source: Path | bytes) -> Path:
    dest = root / rel
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(source if isinstance(source, bytes) else source.read_bytes())
    return dest


@pytest.fixture
def library(tmp_path):
    """Pasta de entrada temporária (cópia em tmp, fora do repositório) com subpastas = coleções."""
    src = tmp_path / "Livros"
    put(src, "solto.txt", TXT / "pt_conto_cp1252.txt")
    put(src, "Contos/conto utf8.txt", TXT / "pt_conto_utf8_crlf.txt")
    put(src, "Contos/Clássicos/O Farol.epub", EPUB / "v22_formatacao_rf14.epub")
    put(src, "Contos/Clássicos/Coração Ação.epub", EPUB / "v11_nome_do_arquivo_acentuado_Coração_Ação.epub")
    put(src, "Problemas/protegido.epub", EPUB / "r11_drm_adobe_adept.epub")
    put(src, "Problemas/corrompido.epub", EPUB / "r07_zip_truncado.epub")
    put(src, "Problemas/manual.pdf", b"%PDF-1.4")
    return src


def books(out: Path) -> dict[str, bytes]:
    root = out / "books"
    return {p.relative_to(root).as_posix(): p.read_bytes() for p in root.rglob("*")
            if p.is_file() and not p.name.startswith(".")}


def run(*args) -> int:
    return main([str(a) for a in args])


def test_batch_writes_collections_and_reports_every_book(library, tmp_path, capsys):
    out = tmp_path / "SD"
    code = run(library, "--out", out)
    report = capsys.readouterr().out
    assert code == 1, "há um livro com erro"
    written = books(out)
    assert set(written) == {
        "solto.txt", "Contos/conto utf8.txt", "Contos/Clássicos/O Farol.epub",
        "Contos/Clássicos/Coração Ação.epub",
    }
    assert written["solto.txt"] == (TXT / "pt_conto_utf8.txt").read_bytes()
    validate_epub(written["Contos/Clássicos/O Farol.epub"])
    assert "DRM" in report and "protegido.epub" in report
    assert "corrompido.epub" in report and "erro" in report
    assert "manual.pdf" in report and "formato não suportado" in report
    assert "convertidos: 4" in report and "ignorados: 2" in report and "erros: 1" in report


def test_second_run_changes_nothing_and_duplicates_nothing(library, tmp_path, capsys):
    out = tmp_path / "SD"
    run(library, "--out", out)
    first = books(out)
    mtimes = {p: p.stat().st_mtime_ns for p in (out / "books").rglob("*") if p.is_file()}
    capsys.readouterr()
    run(library, "--out", out)
    report = capsys.readouterr().out
    assert books(out) == first
    assert {p: p.stat().st_mtime_ns for p in (out / "books").rglob("*") if p.is_file()} == mtimes
    assert "inalterados: 4" in report and "convertidos: 0" in report


def test_without_state_file_identical_output_is_still_recognized(library, tmp_path, capsys):
    out = tmp_path / "SD"
    run(library, "--out", out)
    (out / "books" / ".cyd-convert.json").unlink()
    capsys.readouterr()
    run(library, "--out", out)
    assert "inalterados: 4" in capsys.readouterr().out


def test_force_rewrites(library, tmp_path, capsys):
    out = tmp_path / "SD"
    run(library, "--out", out)
    capsys.readouterr()
    run(library, "--out", out, "--force")
    assert "convertidos: 4" in capsys.readouterr().out


def test_changed_source_updates_its_own_output(library, tmp_path, capsys):
    out = tmp_path / "SD"
    run(library, "--out", out)
    put(library, "solto.txt", b"Texto novo.\r\n")
    capsys.readouterr()
    run(library, "--out", out)
    report = capsys.readouterr().out
    assert books(out)["solto.txt"] == b"Texto novo.\n"
    assert "atualizado" in report


def test_foreign_file_is_never_overwritten_without_force(library, tmp_path, capsys):
    out = tmp_path / "SD"
    put(out / "books", "solto.txt", b"arquivo do usuario")
    code = run(library, "--out", out)
    report = capsys.readouterr().out
    assert books(out)["solto.txt"] == b"arquivo do usuario"
    assert "já existe" in report
    assert code == 1
    run(library, "--out", out, "--force")
    assert books(out)["solto.txt"] == (TXT / "pt_conto_utf8.txt").read_bytes()


def test_dry_run_writes_nothing(library, tmp_path, capsys):
    out = tmp_path / "SD"
    code = run(library, "--out", out, "--dry-run")
    report = capsys.readouterr().out
    assert not (out / "books").exists()
    assert code == 1
    assert "Contos/Clássicos/O Farol.epub" in report


def test_by_author_groups_books_by_author(library, tmp_path):
    out = tmp_path / "SD"
    run(library, "--out", out, "--by-author")
    written = books(out)
    assert "Projeto cyd-ereader/O Farol.epub" in written
    assert "Autor desconhecido/solto.txt" in written


def test_ascii_names(library, tmp_path):
    out = tmp_path / "SD"
    run(library, "--out", out, "--ascii-names")
    assert "Contos/Classicos/Coracao Acao.epub" in books(out)


def test_single_file_input_goes_to_the_books_root(tmp_path):
    src = put(tmp_path / "in", "Meu Livro.txt", TXT / "pt_conto_utf8_bom.txt")
    out = tmp_path / "SD"
    assert run(src, "--out", out) == 0
    assert set(books(out)) == {"Meu Livro.txt"}


def test_out_named_books_is_used_directly(tmp_path):
    src = put(tmp_path / "in", "a.txt", TXT / "pt_conto_utf8.txt")
    out = tmp_path / "SD" / "books"
    run(src, "--out", out)
    assert (out / "a.txt").exists() and not (out / "books").exists()


def test_output_inside_input_is_not_reprocessed(tmp_path, capsys):
    src = tmp_path / "Livros"
    put(src, "a.txt", TXT / "pt_conto_utf8.txt")
    run(src, "--out", src)
    capsys.readouterr()
    run(src, "--out", src)
    report = capsys.readouterr().out
    assert set(books(src)) == {"a.txt"}
    assert "inalterados: 1" in report


def test_strip_gutenberg_option(tmp_path):
    text = (b"Header\n*** START OF THE PROJECT GUTENBERG EBOOK X ***\nCorpo.\n"
            b"*** END OF THE PROJECT GUTENBERG EBOOK X ***\nFooter\n")
    src = put(tmp_path / "in", "g.txt", text)
    run(src, "--out", tmp_path / "a")
    run(src, "--out", tmp_path / "b", "--strip-gutenberg")
    assert books(tmp_path / "a")["g.txt"] == text
    assert books(tmp_path / "b")["g.txt"] == b"Corpo.\n"


def test_html_input_becomes_epub(tmp_path):
    html = "<html><head><title>Página</title><style>p{}</style></head><body><h1>Oi</h1><p>Olá, mundo.</p></body></html>"
    src = put(tmp_path / "in", "pagina.html", html.encode("utf-8"))
    run(src, "--out", tmp_path / "SD")
    epub = validate_epub(books(tmp_path / "SD")["pagina.epub"])
    assert "Olá, mundo." in epub.text()


def test_empty_txt_is_skipped(tmp_path, capsys):
    src = put(tmp_path / "in", "vazio.txt", TXT / "vazio.txt")
    assert run(src, "--out", tmp_path / "SD") == 0
    assert "vazio" in capsys.readouterr().out
    assert books(tmp_path / "SD") == {}


def test_name_collisions_get_a_suffix(tmp_path):
    src = tmp_path / "in"
    put(src, "Livro..txt", TXT / "pt_conto_utf8.txt")
    put(src, "Livro.txt", TXT / "pt_conto_cp1252.txt")
    run(src, "--out", tmp_path / "SD")
    assert set(books(tmp_path / "SD")) == {"Livro.txt", "Livro (2).txt"}


def test_missing_input_is_a_usage_error(tmp_path, capsys):
    assert run(tmp_path / "nao-existe", "--out", tmp_path / "SD") == 2
