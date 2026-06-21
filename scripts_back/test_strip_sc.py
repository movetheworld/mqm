from pathlib import Path
import re
import recover_qmu_cpp as r

raw = Path("src/qmu.cpp").read_text(encoding="utf-8")
seg = r.pick_clean_segment(raw)
print("before", len(re.findall(r"void QMU::(?:Thread_|Method_)", seg)))
body = r.strip_sc_functions(seg)
print("after", len(re.findall(r"void QMU::(?:Thread_|Method_)", body)))
print("lines", body.count("\n"))
