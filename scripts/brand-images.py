"""Makes the images of the welcome page (src/ui/images) of the installer (cmake/installer) and of the virtual camera (src/app) from the brand kit (assets/brand). Run it again only when the logo changes.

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
full = mark.copy()
mark.thumbnail((232, 232), Image.LANCZOS)
side.paste(mark, ((side.width - mark.width) // 2, (side.height - mark.height) // 2), mark)
side.save(root / "cmake/installer/side.bmp")

off = Image.new("RGB", (3840, 2160), "#101116")  # what other programs see while the virtual camera is off, in place of OBS's logo
full.thumbnail((960, 960), Image.LANCZOS)
off.paste(full, ((off.width - full.width) // 2, 420), full)
pen = ImageDraw.Draw(off)
x, y, u, grey = 1760, 1440, 20, "#9AA1AF"  # the camera of GIcon.qml, a 16 x 16 grid, but solid: it is seen small in a call
pen.rounded_rectangle((x + 1 * u, y + 3.5 * u, x + 10.5 * u, y + 12.5 * u), 1.5 * u, fill=grey)
pen.polygon([(x + 11.2 * u, y + 7 * u), (x + 15 * u, y + 4.6 * u), (x + 15 * u, y + 11.4 * u), (x + 11.2 * u, y + 9 * u)], fill=grey)
pen.line([(x + 2.4 * u, y + 0.6 * u), (x + 15.4 * u, y + 13.6 * u)], fill="#101116", width=round(1.6 * u))
pen.line([(x + 1.2 * u, y + 1.2 * u), (x + 14.8 * u, y + 14.8 * u)], fill=grey, width=round(1.5 * u))
off.resize((1920, 1080), Image.LANCZOS).save(root / "src/app/camera-off.png", optimize=True)
