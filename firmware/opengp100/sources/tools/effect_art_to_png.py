"""Turns the PPM files of dump_effect_art into PNGs for the Editor tab:  python effect_art_to_png.py <ppm dir> <png dir>
(needs PySide6; run it with QT_QPA_PLATFORM=offscreen)."""
import sys
from pathlib import Path

from PySide6.QtGui import QGuiApplication, QImage

app = QGuiApplication([])
src, dst = Path(sys.argv[1]), Path(sys.argv[2])
dst.mkdir(parents=True, exist_ok=True)
for ppm in sorted(src.glob("*.ppm")):
    raw = ppm.read_bytes()
    _, size, _, body = raw.split(b"\n", 3)
    w, h = map(int, size.split())
    QImage(body, w, h, w * 3, QImage.Format_RGB888).copy().save(str(dst / (ppm.stem + ".png")))
