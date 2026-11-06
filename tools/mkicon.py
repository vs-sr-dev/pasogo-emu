# res/pasogo-emu.png and res/pasogo-emu.ico (the Windows icon built into pasogo-emu.exe): a
# handheld drawn on a 32x32 pixel grid -- the case, the LCD with a corner of a Go board and two
# stones, the pad, the two buttons -- scaled up without smoothing. Needs Pillow. After bpc-emu's,
# same author.
import os
from PIL import Image, ImageDraw

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")

CASE, EDGE, SHADE = (0xDC, 0xDC, 0xD4, 255), (0x40, 0x44, 0x50, 255), (0xA8, 0xA8, 0xA0, 255)
LCD, INK = (0xB4, 0xBE, 0xAA, 255), (0x28, 0x3C, 0x78, 255)
PAD, BUTTON = (0x30, 0x34, 0x40, 255), (0x50, 0x58, 0x70, 255)

img = Image.new("RGBA", (32, 32), (0, 0, 0, 0))
d = ImageDraw.Draw(img)
d.rounded_rectangle((1, 5, 30, 26), radius=4, fill=CASE, outline=EDGE)
d.line((3, 25, 28, 25), fill=SHADE)
# the LCD: three grid lines each way, a black stone and a white one on their crossings
d.rectangle((8, 8, 23, 22), fill=EDGE)
d.rectangle((9, 9, 22, 21), fill=LCD)
for k in (11, 15, 19):
    d.line((k, 9, k, 21), fill=INK)
for k in (11, 15, 19):
    d.line((9, k, 22, k), fill=INK)
# stones of 5x5 pixels with the corners cut, drawn point by point: a black one on the middle
# crossing, a white one (an outline) on the top right crossing
def stone(cx, cy, black):
    for dy in range(-2, 3):
        for dx in range(-2, 3):
            if abs(dx) == 2 and abs(dy) == 2:
                continue
            edge = abs(dx) == 2 or abs(dy) == 2
            d.point((cx + dx, cy + dy), fill=INK if black or edge else LCD)
stone(15, 15, True)
stone(19, 11, False)
# the pad and the two buttons
d.rectangle((2, 14, 6, 16), fill=PAD)
d.rectangle((3, 13, 5, 17), fill=PAD)
d.point((4, 15), fill=SHADE)
d.ellipse((24, 11, 27, 14), fill=BUTTON, outline=EDGE)
d.ellipse((26, 16, 29, 19), fill=BUTTON, outline=EDGE)

big = img.resize((256, 256), Image.NEAREST)
os.makedirs(os.path.join(ROOT, "res"), exist_ok=True)
big.save(os.path.join(ROOT, "res", "pasogo-emu.png"))
big.save(os.path.join(ROOT, "res", "pasogo-emu.ico"),
         sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
