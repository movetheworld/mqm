from pathlib import Path
import re

raw = Path("src/qmu.cpp").read_text(encoding="utf-8")
markers = [m.start() for m in re.finditer(r"constexpr unsigned int kHostDbFifoDepth", raw)]
print("markers", len(markers))
for i in range(1, min(4, len(markers) - 1)):
    s = raw.rfind("/*", 0, markers[i])
    e = markers[i + 1]
    seg = raw[s:e]
    n_sc = len(re.findall(r"void QMU::(?:Thread_|Method_)", seg))
    print(f"seg{i}: chars={len(seg)} lines={seg.count(chr(10))} sc={n_sc}")
