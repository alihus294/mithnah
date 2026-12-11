"""Make tools/content importable for the tests."""
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
TOOLS = str(REPO / "tools" / "content")
if TOOLS not in sys.path:
    sys.path.insert(0, TOOLS)
