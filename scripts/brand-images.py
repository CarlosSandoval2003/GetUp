"""Makes the images of the welcome page (src/ui/images) and of the installer (cmake/installer) from the brand kit (assets/brand). Run it again only when the logo changes.

usage: python scripts/brand-images.py      (needs Pillow; GetUp itself does not)
The star gets a layer of its own, so that BrandLogo.qml can move it. The numbers here and there are pixels of the kit's 1448x1086 wordmark.
"""
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

root = Path(__file__).resolve().parent.parent
logo = Image.open(root / "assets/brand/01-Logos/GetUp-Jelly-Orbit-Transparent.png").convert("RGBA")
out = root / "src/ui/images"
WORD, STAR, WIDTH = (30, 210, 1420, 826), (1165, 205, 1385, 445), 720  # shown up to 360 wide: sharp at 200 %

# The outline follows the star only where the orbit touches it; the rest is empty.
outline = [(1168, 334), (1214, 317.5), (1230, 311), (1240, 302), (1240, 290), (1270, 205), (1300, 205), (1310, 290), (1385, 320), (1385, 335), (1345, 345),
           (1323, 347), (1310, 354), (1301, 362), (1290, 376), (1290, 444), (1240, 444), (1230, 375), (1200, 350), (1168, 340)]
mask = Image.new("L", (logo.width * 4, logo.height * 4))
ImageDraw.Draw(mask).polygon([(x * 4, y * 4) for x, y in outline], fill=255)
mask = mask.resize(logo.size, Image.LANCZOS)
alpha = logo.getchannel("A").point(lambda a: 0 if a <= 10 else a)  # the kit has a faint haze around the logo


def save(name, layer, box):
    im = logo.copy()
    im.putalpha(layer)
    scale = WIDTH / (WORD[2] - WORD[0])
    im.crop(box).resize((round((box[2] - box[0]) * scale), round((box[3] - box[1]) * scale)), Image.LANCZOS).save(out / name, optimize=True)


save("logo-word.png", ImageChops.multiply(alpha, ImageChops.invert(mask)), WORD)
save("logo-star.png", ImageChops.multiply(alpha, mask), STAR)
glint = Image.new("L", (96, 96))
ImageDraw.Draw(glint).ellipse((34, 34, 62, 62), fill=255)
glint = glint.filter(ImageFilter.GaussianBlur(11)).point(lambda a: min(255, a * 2))
white = Image.new("RGBA", glint.size, (255, 255, 255, 0))
white.putalpha(glint)
white.save(out / "logo-glint.png", optimize=True)

side = Image.new("RGB", (328, 628), "#101116")  # the installer's last page, at twice its size: sharp at 200 %. The colour is canvas in Theme.qml
mark = Image.open(root / "assets/brand/02-Isotype/GetUp-G-Orbit-Transparent.png").convert("RGBA")
mark.putalpha(mark.getchannel("A").point(lambda a: 0 if a <= 10 else a))
mark = mark.crop(mark.getchannel("A").getbbox())
mark.thumbnail((232, 232), Image.LANCZOS)
side.paste(mark, ((side.width - mark.width) // 2, (side.height - mark.height) // 2), mark)
side.save(root / "cmake/installer/side.bmp")
