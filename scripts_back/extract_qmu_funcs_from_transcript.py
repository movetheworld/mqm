#!/usr/bin/env python3
"""Extract QMU helper implementations from agent transcript JSONL."""
from __future__ import annotations

import json
import re
from pathlib import Path

_TRANSCRIPT_REL = (
    "agent-transcripts/b73cd2b3-d9e4-4b0b-af0f-934ca29e93ba/"
    "b73cd2b3-d9e4-4b0b-af0f-934ca29e93ba.jsonl"
)
_CANDIDATES = [
    Path("/mnt/c/Users/母文道/.cursor/projects/d-mqm-fold-mqm-project-test")
    / _TRANSCRIPT_REL,
    Path(
        r"C:\Users\母文道\.cursor\projects\d-mqm-fold-mqm-project-test"
    )
    / _TRANSCRIPT_REL,
]
TRANSCRIPT = next((p for p in _CANDIDATES if p.is_file()), _CANDIDATES[0])

FUNCS = [
    ("void", "update_bps_crs_for_leaf"),
    ("sc_dt::sc_uint<28>", "leaf_crs_queue_depth"),
    ("void", "apply_bps_credit_to_surplus_table"),
    ("void", "apply_pps_credit_surplus"),
    ("CRC_SPACE::CrsStatus", "pps_crs_for_leaf"),
    ("void", "refresh_qmu_fifo_status"),
    ("void", "sync_chan_bd_threshold_from_regs"),
    ("void", "update_flow_control"),
    ("void", "update_credit_balance"),
    ("sc_dt::sc_uint<32>", "local_to_global_qid"),
]


def collect_text(obj: dict) -> str:
    parts: list[str] = []
    msg = obj.get("message")
    if not isinstance(msg, dict):
        return ""
    for c in msg.get("content", []):
        if c.get("type") == "text":
            parts.append(c.get("text", ""))
        elif c.get("name") == "StrReplace":
            inp = c.get("input", {})
            parts.append(inp.get("new_string", ""))
    return "\n".join(parts)


def extract_fn(text: str, ret: str, name: str) -> str | None:
    pat = re.compile(
        rf"(/\*[\s\S]*?\*/\s*)?"
        rf"(?:{re.escape(ret)}\s+)?QMU::{re.escape(name)}\([^)]*\)\s*(?:const\s*)?\{{",
        re.MULTILINE,
    )
    best: str | None = None
    best_body = 0
    for m in pat.finditer(text):
        brace = text.find("{", m.end() - 1)
        if brace < 0:
            continue
        depth = 0
        j = brace
        while j < len(text):
            ch = text[j]
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth == 0:
                    j += 1
                    break
            j += 1
        body = text[brace:j]
        if body.count(";") < 2:
            continue
        if len(body) <= best_body:
            continue
        start = m.start()
        best_body = len(body)
        best = text[start:j].strip()
    return best


def main() -> None:
    blobs: list[str] = []
    with TRANSCRIPT.open(encoding="utf-8") as f:
        for line in f:
            try:
                o = json.loads(line)
            except json.JSONDecodeError:
                continue
            blobs.append(collect_text(o))

    out_dir = Path(__file__).resolve().parent / "_extracted"
    out_dir.mkdir(parents=True, exist_ok=True)

    for ret, name in FUNCS:
        chunk = None
        for blob in reversed(blobs):
            cand = extract_fn(blob, ret, name)
            if cand and (chunk is None or len(cand) > len(chunk)):
                chunk = cand
        path = out_dir / f"{name}.cpp"
        if chunk:
            path.write_text(chunk + "\n", encoding="utf-8")
            print(f"OK {name} ({len(chunk)} chars)")
        else:
            print(f"MISSING {name}")


if __name__ == "__main__":
    main()
