"""Converts the assets of the SDL2 version for the Saturn (needs Pillow and ffmpeg).

The SDL2 version runs in 640x480, the Saturn in 320x240: every picture is scaled by 0.5.
The width of a Saturn sprite must be a multiple of 8: the pictures are padded on the right.
Usage: python convert_assets.py
"""
import re
import subprocess
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
SRC = HERE.parent.parent / "sdl2-space-invaders" / "rd"
DST = HERE / "cd"

START_BUTTON = (102, 144, 141, 164)   # in cd/GAMEOVER.tga
LETTER_HEIGHT = 12                    # of the red text, without the legs of the R


def half(img):
    """Half size, without half transparent pixels (a Saturn pixel is opaque or transparent)."""
    size = ((img.width + 1) // 2, (img.height + 1) // 2)
    small = img.convert("RGBa").resize(size, Image.Resampling.BOX).convert("RGBA")
    small.putalpha(small.getchannel("A").point(lambda a: 255 if a >= 128 else 0))
    return small


def save(img, name):
    padded = Image.new("RGBA", ((img.width + 7) // 8 * 8, img.height), (0, 0, 0, 0))
    padded.paste(img, (0, 0))
    padded.save(DST / name)
    print(name, padded.size)


def sprite(source, name):
    save(half(Image.open(SRC / source).convert("RGBA")), name)


def is_red(pixel):
    return pixel[3] and pixel[0] > pixel[1] + 64 and pixel[0] > pixel[2] + 64


def start_button():
    """The START button, cut out of the old message of the Saturn version (green background).

    It is red and white there: changed to the colors of the Enter key of the SDL2 version (light gray, dark text).
    """
    button = Image.open(DST / "GAMEOVER.tga").convert("RGBA").crop(START_BUTTON)
    pixels = button.load()
    for y in range(button.height):
        for x in range(button.width):
            r, g, b, _ = pixels[x, y]
            if g > r and g > b:
                # (the white border is blended with the green)
                if r < 90:
                    pixels[x, y] = (0, 0, 0, 0)
                    continue
                g = 255
            # (g: 0 in the red, 255 in the white)
            pixels[x, y] = (240 - g * 180 // 255,) * 3 + (255,)
    return button.crop(button.getchannel("A").getbbox())


def message(source, name):
    """A message of the SDL2 version, with the START button instead of the Enter key.

    The red glow around the title is half transparent: removed, it would be an opaque pink border here.
    """
    img = Image.open(SRC / source).convert("RGBA")
    img.putalpha(img.getchannel("A").point(lambda a: 255 if a >= 250 else 0))
    img = half(img)
    img = img.crop(img.getchannel("A").getbbox())
    pixels = img.load()
    # The title, an empty row, then "PRESS (Enter) TO RESTART": only the text is red
    split = next(y for y in range(img.height) if not any(pixels[x, y][3] for x in range(img.width)))
    # The border of the title keeps a trace of the glow: black
    for y in range(split):
        for x in range(img.width):
            r, g, b, a = pixels[x, y]
            if a and r > g + 8:
                pixels[x, y] = (0, 0, 0, 255)
    line = Image.new("RGBA", (img.width, img.height - split), (0, 0, 0, 0))
    for y in range(line.height):
        for x in range(line.width):
            if is_red(pixels[x, y + split]):
                line.putpixel((x, y), pixels[x, y + split])
    used = [line.crop((x, 0, x + 1, line.height)).getbbox() is not None for x in range(line.width)]
    # The place of the key is the widest gap of the line
    gaps = [m.span() for m in re.finditer("0+", "".join("1" if u else "0" for u in used))]
    left, right = max(gaps, key=lambda gap: gap[1] - gap[0])
    button = start_button()
    extra = max(0, button.width + 6 - (right - left))
    top, bottom = line.getbbox()[1], line.getbbox()[3]

    out = Image.new("RGBA", (img.width + extra, split + bottom), (0, 0, 0, 0))
    out.paste(img.crop((0, 0, img.width, split)), (extra // 2, 0))
    out.paste(line.crop((0, 0, left, bottom)), (0, split))
    out.paste(line.crop((right, 0, line.width, bottom)), (right + extra, split))
    x = left + (right + extra - left - button.width) // 2
    y = split + top + (LETTER_HEIGHT - button.height) // 2
    out.alpha_composite(button, (x, y))
    save(out, name)


def background(source, name):
    img = Image.open(SRC / source).convert("RGB")
    img.resize((320, 240), Image.Resampling.LANCZOS).save(DST / name)
    print(name, (320, 240))


def font():
    """One 8x12 cell per digit, and the label of the score."""
    ttf = ImageFont.truetype(str(SRC / "vermin_vibes_1989.ttf"), 12)

    def text(string, width, x=0):
        img = Image.new("RGBA", (width, 12), (0, 0, 0, 0))
        draw = ImageDraw.Draw(img)
        draw.fontmode = "1"
        draw.text((x, 0), string, font=ttf, fill=(255, 255, 255, 255))
        return img

    digits = Image.new("RGBA", (80, 12), (0, 0, 0, 0))
    for i in range(10):
        # (the bar in the 0 of this font fills it at this size, it looks like a 8: the letter O instead)
        digits.paste(text("O" if i == 0 else str(i), 8), (i * 8, 0))
    save(digits, "DIGITS.TGA")
    save(text("SCORE:", int(ttf.getlength("SCORE:")) + 1), "SCORE.TGA")


def sound(source, name):
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(SRC / source), "-ac", "1", "-ar", "22050",
                    "-c:a", "pcm_s16le", "-map_metadata", "-1", "-fflags", "+bitexact", str(DST / name)], check=True)
    print(name)


background("space3.png", "BG.TGA")
background("fmg_splash.png", "SPLASH.TGA")
sprite("invader32x32x4.png", "INVADERS.TGA")
sprite("explode.png", "BOOM.TGA")
sprite("player.png", "SHIP.TGA")
sprite("bullet.png", "SHOT.TGA")
sprite("enemy-bullet.png", "ESHOT.TGA")
message("gameover_ui.png", "OVERUI.TGA")
message("win_ui.png", "WINUI.TGA")
font()
sound("blaster.mp3", "BLASTER.WAV")
sound("pusher.wav", "PUSHER.WAV")
sound("explode1.wav", "BOOM.WAV")
