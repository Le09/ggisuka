"""PNG -> raw image embedded in dinput8.dll (src/assets.S).

python3 tools/logo/pack.py assets/plusr.png build/plusr.bin
Format: uint32 width, uint32 height, then width*height BGRA pixels, top row first. """
import struct
import sys
from PIL import Image

im = Image.open(sys.argv[1]).convert("RGBA")
r, g, b, a = im.split()
data = Image.merge("RGBA", (b, g, r, a)).tobytes()
with open(sys.argv[2], "wb") as f:
    f.write(struct.pack("<II", im.width, im.height) + data)
