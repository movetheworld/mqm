#!/usr/bin/env python3
"""仅重新生成架构图 PNG（不写入 docx）。"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
from generate_design_doc import configure_matplotlib_cjk, generate_diagrams, HAS_MPL

if __name__ == "__main__":
    if not HAS_MPL:
        sys.exit("matplotlib not installed")
    print("Resolving CJK font...")
    configure_matplotlib_cjk()
    print("Generating diagrams...")
    generate_diagrams()
    print("OK:", ROOT / "docs" / "diagrams")
