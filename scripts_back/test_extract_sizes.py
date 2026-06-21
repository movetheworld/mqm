from pathlib import Path
import recover_qmu_cpp as r

raw = Path("src/qmu.cpp").read_text(encoding="utf-8")
for name in r.PROCESS_ORDER:
    chunk = r.extract_function(raw, name)
    print(name, len(chunk), chunk.count("\n"))
