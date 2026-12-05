"""Configuração comum: põe o pacote no sys.path e aponta para as fixtures do repositório."""
import sys
from pathlib import Path

import pytest

CONVERTER_DIR = Path(__file__).resolve().parents[1]
REPO_ROOT = CONVERTER_DIR.parents[1]
FIXTURES = REPO_ROOT / "test" / "fixtures"

if str(CONVERTER_DIR) not in sys.path:
    sys.path.insert(0, str(CONVERTER_DIR))


@pytest.fixture
def fixtures() -> Path:
    return FIXTURES
