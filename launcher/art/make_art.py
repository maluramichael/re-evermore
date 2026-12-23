# The picture on the front of the launcher's box: an alchemist's flask in a night jungle, drawn from shapes, so that the
# repository holds nothing of the game. The main thing sits in the middle, the top stays free for the name and the
# bottom right for Play. Run after a change:
#   uv run --no-project --with pillow launcher/art/make_art.py
import math
import random
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

HERE = Path(__file__).resolve().parent
SCALE = 2  # drawn twice as large and scaled down, for smooth edges
W, H = 900, 1000
SKY_TOP, SKY_LOW = (7, 18, 14), (44, 96, 66)
GOLD, PALE, GLASS = (224, 187, 90), (255, 236, 170), (170, 214, 190)
RED = (196, 68, 40)


def pts(*points):
    return [(x * SCALE, y * SCALE) for x, y in points]


def disc(d, x, y, r, fill):
    d.ellipse(pts((x - r, y - r), (x + r, y + r)), fill=fill)


def leaf(d, x, y, length, angle, colour):
    a = math.radians(angle)
    tip = (x + math.cos(a) * length, y + math.sin(a) * length)
    side = length * 0.2
    mid = (x + math.cos(a) * length * 0.45, y + math.sin(a) * length * 0.45)
    left = (mid[0] - math.sin(a) * side, mid[1] + math.cos(a) * side)
    right = (mid[0] + math.sin(a) * side, mid[1] - math.cos(a) * side)
    d.polygon(pts((x, y), left, tip, right), fill=colour)


def foliage(d, rng, base, height, colour, count):
    for _ in range(count):
        x, y = rng.uniform(-40, W + 40), rng.uniform(base - height, base + 80)
        for k in range(rng.randint(4, 7)):
            leaf(d, x, y, rng.uniform(50, 120), -90 + (k - 3) * rng.uniform(22, 40), colour)


def glow(img, x, y, r, colour, strength):
    mask = Image.new("L", img.size)
    ImageDraw.Draw(mask).ellipse(pts((x - r, y - r), (x + r, y + r)), fill=strength)
    mask = mask.filter(ImageFilter.GaussianBlur(r * SCALE * 0.45))
    return Image.composite(Image.new("RGB", img.size, colour), img, mask)


def flask(d, cx, cy, r):
    neck = r * 0.26
    top = cy - r * 2.0
    d.polygon(pts((cx - neck, cy - r * 0.9), (cx - neck, top), (cx + neck, top), (cx + neck, cy - r * 0.9)), fill=GLASS)
    disc(d, cx, cy, r, GLASS)
    disc(d, cx, cy, r - 9, (24, 52, 40))
    d.rectangle(pts((cx - neck + 9, top), (cx + neck - 9, cy - r * 0.8)), fill=(24, 52, 40))
    d.chord(pts((cx - r + 16, cy - r + 16), (cx + r - 16, cy + r - 16)), 345, 195, fill=GOLD)
    d.ellipse(pts((cx - r * 0.87, cy - 58), (cx + r * 0.87, cy - 8)), fill=PALE)
    d.rounded_rectangle(pts((cx - neck - 18, top - 16), (cx + neck + 18, top + 8)), radius=8 * SCALE, fill=GLASS)
    d.rounded_rectangle(pts((cx - neck - 4, top - 66), (cx + neck + 4, top - 14)), radius=10 * SCALE, fill=RED)
    d.arc(pts((cx - r + 24, cy - r + 24), (cx + r - 24, cy + r - 24)), 190, 250, fill=(236, 250, 240), width=10 * SCALE)


def main():
    rng = random.Random(5904)
    img = Image.new("RGB", (W * SCALE, H * SCALE))
    d = ImageDraw.Draw(img)
    for y in range(H):
        t = min(1.0, y / 800)
        d.rectangle(pts((0, y), (W, y + 1)), fill=tuple(round(a + (b - a) * t) for a, b in zip(SKY_TOP, SKY_LOW)))
    for _ in range(90):
        disc(d, rng.uniform(0, W), rng.uniform(0, 430), rng.uniform(0.8, 2.4), rng.choice([PALE, GLASS]))
    d.polygon(pts((-20, 790), (170, 500), (290, 640), (430, 470), (640, 700), (760, 580), (920, 760), (920, H), (-20, H)),
              fill=(20, 54, 40))
    foliage(d, rng, 790, 90, (16, 45, 32), 60)
    img = glow(img, 450, 620, 300, GOLD, 120)
    d = ImageDraw.Draw(img)
    flask(d, 450, 650, 190)
    for _ in range(34):  # what rises out of the flask
        t = rng.random()
        x = 450 + math.sin(t * 9) * 60 * t + rng.uniform(-24, 24)
        y = 215 - t * 90 + rng.uniform(-20, 20)
        disc(d, x, y, rng.uniform(2, 9) * (1 - t * 0.6), rng.choice([GOLD, PALE]))
    foliage(d, rng, 960, 70, (9, 28, 20), 50)
    foliage(d, rng, 1040, 40, (5, 16, 11), 40)
    img.resize((W, H), Image.LANCZOS).save(HERE / "title.png", optimize=True)


main()
