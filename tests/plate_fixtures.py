from pathlib import Path
from PIL import Image, ImageDraw
import io
import runpy
import sys

output = Path(sys.argv[1])
output.mkdir(parents=True, exist_ok=True)
mod = runpy.run_path(str(Path(__file__).resolve().parents[1] / "tools" / "make_test_plate.py"))
for i, (text, w, top, shift) in enumerate([
    ("ABC123", 300, 67, -11), ("XYZ789", 290, 151, 7), ("MWQ086", 256, 140, -17),
    ("OEI582", 340, 81, 5), ("TYU609", 310, 85, 13), ("ABC123", 276, 210, -24),
    ("", 300, 80, 0),
]):
    fw, fh = 480, 320
    frame = Image.new("RGB", (fw, fh), (78, 83, 90))
    if text:
        plate = Image.new("RGB", (420, 140), mod["BORDER"])
        canvas = ImageDraw.Draw(plate)
        canvas.rectangle((10,10,409,129), fill=(240, 240, 238))
        for x,y in mod["marks"](text):
            canvas.rectangle((x*10,y*10,x*10+9,y*10+9), fill=(15,15,15))
        frame.paste(plate.resize((w, round(w/3)), Image.Resampling.BOX), ((fw-w)//2+shift, top))
    jpeg = io.BytesIO()
    frame.save(jpeg, format="JPEG", quality=78, subsampling=2)
    jpeg.seek(0)
    pixels = Image.open(jpeg).convert("RGB").resize((120,80), Image.Resampling.BOX)
    (output / f"plate-{i}.rgb").write_bytes(pixels.tobytes())
