"""Bake the game's HUD typeface for the Wii U software rasterizer."""
from PIL import Image, ImageDraw, ImageFont

with open("build/wiiu/font.inc", "w") as out:
    for size in (18, 27, 40):
        font = ImageFont.truetype("assets/Barlow-SemiBold.ttf", size)
        print("{", file=out)
        for code in [*range(32,127), 0xed]:
            glyph = Image.new("1", (size,size+6))
            ImageDraw.Draw(glyph).text((0,0), chr(code), font=font, fill=1)
            print("{",round(font.getlength(chr(code))),",{", file=out)
            for y in range(size+6):
                mask = sum(1 << x for x in range(size) if glyph.getpixel((x,y)))
                print(hex(mask)+",", file=out)
            print("}},", file=out)
        print("},",file=out)

# Embed the devkitPro position/colour shader so standalone RPX launches work.
from pathlib import Path
shader = Path(__file__).with_name("mvp.gsh").read_bytes()
Path("build/wiiu/shader.inc").write_text(",".join(map(str, shader)))

# Approximate high-resolution outlines with trapezoids. Stop each strip
# when a counter opens/closes or either edge departs from a straight line.
import re

def strips(image):
    rows = []
    for y in range(image.height):
        row = bytes(image.crop((0,y,image.width,y+1)).convert("L").tobytes())
        rows.append([m.span() for m in re.finditer(b"\\xff+",row)])
    y = 0
    while y < len(rows):
        end = y
        while rows[y] and end+1 < len(rows) and len(rows[end+1]) == len(rows[y]):
            n = end+1-y
            if any(abs((actual-start)*n-(stop-start)*j) > 1.15*n
                   for j in range(1,n)
                   for left,right,test in zip(rows[y],rows[end+1],rows[y+j])
                   for start,stop,actual in zip(left,right,test)):
                break
            end += 1
        for (a,b),(c,d) in zip(rows[y],rows[end]):
            yield (a-32,b-32,c-32,d-32,y,end+1)
        y = end+1

with open("build/wiiu/type.inc", "w") as out:
    shapes = []
    print("static constexpr FaceGlyph faces[3][96]={",file=out)
    for name in ("Barlow-SemiBold", "BarlowCondensed-ExtraBoldItalic", "Spectral-BoldItalic"):
        font = ImageFont.truetype("assets/" + name + ".ttf", 192)
        print("{", file=out)
        for code in [*range(32,127), 0xed]:
            ch = chr(code)
            glyph = Image.new("1",(288,224))
            ImageDraw.Draw(glyph).text((32,157),ch,font=font,fill=1,anchor="ls")
            first = len(shapes)
            shapes.extend(strips(glyph))
            print("{",round(font.getlength(ch)),",",first,",",len(shapes)-first,"},",file=out)
        print("},",file=out)
    print("};\nstatic constexpr Strip shapes[]={",file=out)
    for shape in shapes:
        print("{",",".join(map(str,shape)),"},",file=out)
    print("};",file=out)
