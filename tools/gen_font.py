# Erzeugt font.h (16 Pixel hohe Laufschrift) aus DejaVu Sans Bold 13px.
# Aufruf: python3 gen_font.py <Pfad/zu/DejaVuSans-Bold.ttf> <Ausgabe font.h>
import sys
from PIL import Image, ImageDraw, ImageFont
F=ImageFont.truetype(sys.argv[1],13)
chars=[chr(c) for c in range(32,127)]+list("ÄÖÜäöüß€°")
BASE=12
glyphs=[]
for ch in chars:
  if ch==' ':
    glyphs.append((ch,[0,0,0,0]));continue
  im=Image.new('L',(30,16),0);d=ImageDraw.Draw(im)
  d.text((4,BASE),ch,font=F,fill=255,anchor='ls')
  px=im.load()
  cols=[]
  for x in range(30):
    v=0
    for y in range(16):
      if px[x,y]>110: v|=1<<y
    cols.append(v)
  nz=[i for i,v in enumerate(cols) if v]
  cols=cols[nz[0]:nz[-1]+1] if nz else [0,0]
  glyphs.append((ch,cols))
H=[".##.##.","#######","#######","#######",".#####.","..###..","...#..."]
cols=[]
for x in range(7):
  v=0
  for y,row in enumerate(H):
    if row[x]=='#': v|=1<<(y+4)
  cols.append(v)
glyphs.append(("♥",cols))
out=["// Automatisch erzeugt: DejaVu Sans Bold 13px, 16 Zeilen hoch, je Spalte 16 Bit (Bit 0 = oben)",
     "struct Glyph { uint32_t cp; uint16_t off; uint8_t w; };"]
data=[];idx=[]
for ch,c in glyphs:
  idx.append((ord(ch),len(data),len(c)));data+=c
out.append("const uint16_t FONT_COLS[] PROGMEM = {")
for i in range(0,len(data),16): out.append("  "+",".join("0x%04X"%v for v in data[i:i+16])+",")
out.append("};")
out.append("const Glyph FONT_GLYPHS[] = {")
for cp,o,w in idx: out.append("  {0x%04X,%d,%d},"%(cp,o,w))
out.append("};")
out.append("const uint16_t FONT_COUNT = %d;"%len(idx))
open(sys.argv[2],'w').write("\n".join(out)+"\n")
print(len(data)*2,"bytes,",len(idx),"glyphs")
