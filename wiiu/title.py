"""Create the Wii U Menu artwork and title layout from project resources."""
from pathlib import Path
from shutil import copyfile
import struct
from zipfile import ZipFile, ZIP_DEFLATED
from PIL import Image, ImageDraw, ImageFont

root = Path(__file__).resolve().parents[1]
title = root / "build/wiiu/title"
meta = title / "meta"
meta.mkdir(exist_ok=True)
copyfile(root/"wiiu/bootMovie.h264", meta/"bootMovie.h264")
# Silent stereo PCM matching the HBL channel's sound header and duration.
samples = 112517
(meta/"bootSound.btsnd").write_bytes(struct.pack(">II", 2, samples) + bytes(samples*4))
(title / "content").mkdir(exist_ok=True)
copyfile(root / "assets/Barlow-OFL.txt", title / "content/Barlow-OFL.txt")
for xml in ("app.xml", "cos.xml", "meta.xml"):
    copyfile(root / "wiiu" / xml, (meta if xml == "meta.xml" else title / "code") / xml)

for name, w, h in [("iconTex",128,128), ("bootTvTex",1280,720),
                   ("bootDrcTex",854,480), ("bootLogoTex",170,42)]:
    icon = name == "iconTex"
    logo = name == "bootLogoTex"
    image = Image.new("RGBA" if icon or logo else "RGB", (w,h), (17,31,48,0 if logo else 255))
    draw = ImageDraw.Draw(image)
    if not logo:
        for i in range(3):
            x = w*(.65+i*.10)
            draw.polygon([(x,0),(x+w*.075,0),(x-w*.24,h),(x-w*.315,h)],
                         ["#223e55","#ff5824","#ffab49"][i])
    font = ImageFont.truetype(str(root/"assets/BarlowCondensed-ExtraBoldItalic.ttf"),
                              int(h*(.73 if icon else .83 if logo else .185)))
    draw.text((w*(.5 if icon or logo else .085), h*.47),
              "RG" if icon else "RACINGGAME", fill="#fff8e8", font=font,
              anchor="mm" if icon or logo else "lm",stroke_width=2 if icon else 0,stroke_fill="#111f30")
    if not icon and not logo:
        sub = ImageFont.truetype(str(root/"assets/Barlow-SemiBold.ttf"),int(h*.042))
        draw.text((w*.09,h*.62),"D U S T L I N E    /    O V A L",font=sub,fill="#ffad55",anchor="lm")
    image.save(meta/(name+".tga"))

# All runtime assets are linked into the RPX. Keep the SD test distinct from the channel.
with ZipFile(title.parent/"RacingGame-SD.zip", "w", ZIP_DEFLATED) as bundle:
    folder = "wiiu/apps/RacingGame-SD/"
    bundle.write(title/"code/RacingGame.rpx", folder+"RacingGame-SD.rpx")
    bundle.write(title/"content/Barlow-OFL.txt", folder+"Barlow-OFL.txt")
    bundle.writestr(folder+"meta.xml", """<app version="1">
  <name>RacingGame SD</name>
  <short_description>Launch RacingGame from SD</short_description>
</app>""")
