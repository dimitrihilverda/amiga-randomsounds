"""Render the generated icon artwork to a PNG so it can be eyeballed."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image
import amigaicon as A

PAL = [(170, 170, 170), (0, 0, 0), (255, 255, 255), (102, 136, 187)]
SCALE = 6

def strip(sets):
    w, h = A.W, A.H
    n = len(sets)
    img = Image.new("RGB", (w * n + 8 * (n - 1), h), (60, 60, 60))
    for i, px in enumerate(sets):
        tile = Image.new("RGB", (w, h))
        tile.putdata([PAL[c] for row in px for c in row])
        img.paste(tile, (i * (w + 8), 0))
    return img.resize((img.width * SCALE, img.height * SCALE), Image.NEAREST)

tn, ts = A.tool_images()
dn, ds = A.drawer_images()
out = sys.argv[1]
strip([tn, ts, dn, ds]).save(out)
print("wrote", out)
