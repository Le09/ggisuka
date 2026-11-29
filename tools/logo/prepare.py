"""logo/logo.png -> assets/plusr.png: trimmed, at most 512 px wide (one
512x256 texture in game).

python3 tools/logo/prepare.py logo/logo.png assets/plusr.png """
import sys
from PIL import Image

im = Image.open(sys.argv[1]).convert("RGBA")
im = im.crop(im.getbbox())
if im.width > 512:
    im = im.resize((512, round(im.height * 512 / im.width)), Image.LANCZOS)
im.save(sys.argv[2])
print(sys.argv[2], im.size)
