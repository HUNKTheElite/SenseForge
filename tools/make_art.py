#!/usr/bin/env python3
"""Generates SenseForge's original controller artwork (SVG -> PNG layers -> icon)."""
import subprocess, pathlib, sys, tempfile
from PIL import Image, ImageChops
OUT = pathlib.Path(__file__).resolve().parent.parent / "assets/art"

SHELL = ("M600 168 L372 168 C318 168 268 176 240 214 C186 292 112 470 96 596 C86 680 116 738 176 740 "
         "C238 742 270 700 306 646 C338 598 376 578 436 578 L764 578 C824 578 862 598 894 646 "
         "C930 700 962 742 1024 740 C1084 738 1114 680 1104 596 C1088 470 1014 292 960 214 C932 176 882 168 828 168 Z")
# dark lower deck that carries both sticks
DECK = ("M330 452 C330 398 374 362 428 362 C470 362 492 388 526 388 L674 388 C708 388 730 362 772 362 "
        "C826 362 870 398 870 452 C870 520 834 578 764 578 L436 578 C366 578 330 520 330 452 Z")
PAD = "M436 176 L764 176 C782 176 792 188 789 206 L770 322 C767 342 754 354 734 354 L466 354 C446 354 433 342 430 322 L411 206 C408 188 418 176 436 176 Z"

def stick(x, y):
    return f'''<g><circle cx="{x}" cy="{y}" r="74" fill="#0c0f18"/><circle cx="{x}" cy="{y}" r="74" fill="none" stroke="#3a4258" stroke-width="2"/>
<ellipse cx="{x}" cy="{y+12}" rx="60" ry="58" fill="#000" opacity=".55" filter="url(#b8)"/>
<circle cx="{x}" cy="{y}" r="58" fill="url(#cap)"/><circle cx="{x}" cy="{y}" r="57" fill="none" stroke="url(#capRim)" stroke-width="3"/>
<circle cx="{x}" cy="{y}" r="41" fill="url(#dish)"/><path d="M{x-34} {y+22} A41 41 0 0 0 {x+34} {y+22}" fill="none" stroke="#5a6480" stroke-width="2" opacity=".7"/></g>'''
def face(x, y):
    return f'''<circle cx="{x}" cy="{y+4}" r="27" fill="#56607a" opacity=".45" filter="url(#b4)"/><circle cx="{x}" cy="{y}" r="25" fill="url(#btn)"/>
<circle cx="{x}" cy="{y}" r="24" fill="none" stroke="#fff" stroke-opacity=".8" stroke-width="1.5"/><circle cx="{x}" cy="{y}" r="15" fill="#c3cad9" opacity=".55"/>'''
def dpad(cx, cy):
    s = ""
    for a in (0, 90, 180, 270):
        s += f'''<g transform="rotate({a} {cx} {cy})"><path d="M{cx-17} {cy-50} Q{cx-17} {cy-56} {cx-11} {cy-56} L{cx+11} {cy-56} Q{cx+17} {cy-56} {cx+17} {cy-50} L{cx+17} {cy-26} L{cx} {cy-9} L{cx-17} {cy-26} Z" fill="#56607a" opacity=".45" filter="url(#b4)" transform="translate(0 3)"/>
<path d="M{cx-17} {cy-50} Q{cx-17} {cy-56} {cx-11} {cy-56} L{cx+11} {cy-56} Q{cx+17} {cy-56} {cx+17} {cy-50} L{cx+17} {cy-26} L{cx} {cy-9} L{cx-17} {cy-26} Z" fill="url(#btn)" stroke="#fff" stroke-opacity=".8" stroke-width="1.5"/></g>'''
    return s

DEFS = '''<defs>
<linearGradient id="shell" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ffffff"/><stop offset=".45" stop-color="#e9edf5"/><stop offset=".8" stop-color="#c2cadb"/><stop offset="1" stop-color="#8f9ab2"/></linearGradient>
<linearGradient id="sideL" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#5f6b88" stop-opacity=".55"/><stop offset=".22" stop-color="#5f6b88" stop-opacity="0"/><stop offset=".78" stop-color="#5f6b88" stop-opacity="0"/><stop offset="1" stop-color="#5f6b88" stop-opacity=".55"/></linearGradient>
<linearGradient id="deck" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#2b3246"/><stop offset=".5" stop-color="#1a1f2e"/><stop offset="1" stop-color="#0e121c"/></linearGradient>
<linearGradient id="glass" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#3a435b"/><stop offset="1" stop-color="#1f2536"/></linearGradient>
<linearGradient id="bump" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#4b556f"/><stop offset="1" stop-color="#1a2030"/></linearGradient>
<radialGradient id="cap" cx=".5" cy=".32" r=".75"><stop offset="0" stop-color="#4a546e"/><stop offset=".7" stop-color="#232a3b"/><stop offset="1" stop-color="#141926"/></radialGradient>
<radialGradient id="dish" cx=".5" cy=".75" r=".8"><stop offset="0" stop-color="#39435b"/><stop offset="1" stop-color="#161b29"/></radialGradient>
<linearGradient id="capRim" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#8b97b5"/><stop offset=".5" stop-color="#2d3548"/><stop offset="1" stop-color="#0c0f18"/></linearGradient>
<linearGradient id="btn" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#f4f6fb"/><stop offset="1" stop-color="#b9c2d5"/></linearGradient>
<linearGradient id="lit" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff" stop-opacity="1"/><stop offset="1" stop-color="#fff" stop-opacity=".62"/></linearGradient>
<filter id="b4" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="3"/></filter>
<filter id="b8" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="8"/></filter>
<filter id="b18" x="-60%" y="-60%" width="220%" height="220%"><feGaussianBlur stdDeviation="18"/></filter>
<filter id="b50" x="-100%" y="-100%" width="300%" height="300%"><feGaussianBlur stdDeviation="50"/></filter>
<clipPath id="cs"><path d="'''+SHELL+'''"/></clipPath></defs>'''

def body():
    trig = ""
    for flip in ("", 'transform="translate(1200 0) scale(-1 1)"'):
        trig += f'''<g {flip}><g transform="translate(0 34)"><path d="M268 178 C276 112 310 84 352 84 C392 84 412 112 416 176 Z" fill="url(#bump)"/><path d="M290 150 C300 112 322 98 352 98 C378 98 394 112 400 142" fill="none" stroke="#7d89a8" stroke-width="3" opacity=".6"/></g>
<path d="M246 206 C262 166 304 150 372 150 L412 150 Q424 150 426 164 L428 200 L246 220 Z" fill="url(#bump)"/><path d="M262 188 C282 164 320 156 372 156 L410 156" fill="none" stroke="#8b97b5" stroke-width="2.5" opacity=".7"/></g>'''
    grips = "".join(f'<circle cx="{x}" cy="{500+i*9}" r="4.5" fill="#0c0f18"/>' for i in range(0) for x in ())
    return DEFS + f'''
<path d="{SHELL}" fill="#05070d" opacity=".55" filter="url(#b18)" transform="translate(0 26)"/>
{trig}
<path d="{SHELL}" fill="url(#shell)"/>
<g clip-path="url(#cs)"><rect width="1200" height="800" fill="url(#sideL)"/>
<path d="{SHELL}" fill="none" stroke="#fff" stroke-width="9" opacity=".9" filter="url(#b4)"/>
<ellipse cx="215" cy="700" rx="120" ry="70" fill="#5b6784" opacity=".35" filter="url(#b18)"/><ellipse cx="985" cy="700" rx="120" ry="70" fill="#5b6784" opacity=".35" filter="url(#b18)"/>
<path d="{DECK}" fill="#4b5672" opacity=".5" filter="url(#b8)"/></g>
<path d="{DECK}" fill="url(#deck)"/><path d="{DECK}" fill="none" stroke="#46506a" stroke-width="2.5"/>
<path d="{PAD}" fill="#5b6784" opacity=".5" filter="url(#b4)" transform="translate(0 4)"/>
<path d="{PAD}" fill="url(#glass)"/><path d="{PAD}" fill="none" stroke="#6b7694" stroke-width="2"/>
<rect x="372" y="214" width="15" height="40" rx="7.5" fill="#3a435b" transform="rotate(-8 380 234)"/><rect x="813" y="214" width="15" height="40" rx="7.5" fill="#3a435b" transform="rotate(8 820 234)"/>
{dpad(278,322)}{face(922,266)}{face(922,378)}{face(866,322)}{face(978,322)}
{stick(436,470)}{stick(764,470)}
<rect x="566" y="440" width="68" height="13" rx="6.5" fill="#46506a"/>
{"".join(f'<circle cx="{570+c*12}" cy="{486+r*12}" r="2.6" fill="#05070d"/>' for r in range(3) for c in range(6))}
<rect x="584" y="536" width="32" height="7" rx="3.5" fill="#5a6480"/>'''

def glow():  # white, tinted at run time by the live light colour
    return DEFS + f'''
<path d="{PAD}" fill="#fff" opacity=".55" filter="url(#b50)"/>
<g clip-path="url(#cs)"><path d="{PAD}" fill="none" stroke="#fff" stroke-width="46" opacity=".55" filter="url(#b18)"/></g>
<path d="{PAD}" fill="url(#lit)" opacity=".92"/>
<path d="{PAD}" fill="none" stroke="#fff" stroke-width="12" opacity=".9" filter="url(#b4)"/><path d="{PAD}" fill="none" stroke="#fff" stroke-width="4"/>'''

def core():  # untinted hot highlight on top of the glow
    return DEFS + f'''<path d="{PAD}" fill="none" stroke="#fff" stroke-width="3.5" opacity=".85"/>
<path d="M452 192 L748 192 C760 192 764 198 762 208 L757 238 C660 222 540 222 443 238 L438 208 C436 198 440 192 452 192 Z" fill="#fff" opacity=".20"/>
<ellipse cx="600" cy="262" rx="150" ry="56" fill="#fff" opacity=".30" filter="url(#b18)"/>'''

def svg(inner, vb="0 0 1200 800", w=1200, h=800):
    return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{vb}" width="{w}" height="{h}">{inner}</svg>'

def render(s, w, h):
    with tempfile.TemporaryDirectory() as t:
        t = pathlib.Path(t)
        (t/"a.html").write_text(f'<style>*{{margin:0}}svg{{display:block}}</style>{s}')
        subprocess.run(["google-chrome","--headless=new","--no-sandbox","--disable-gpu","--hide-scrollbars",
            "--default-background-color=00000000",f"--window-size={w},{h}",f"--screenshot={t/'o.png'}",f"file://{t/'a.html'}"],
            check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=90)
        return Image.open(t/"o.png").convert("RGBA").crop((0,0,w,h)).copy()

def tint(img, c):
    r,g,b,a = img.split()
    return Image.merge("RGBA",[ch.point(lambda v,k=k:int(v*k/255)) for ch,k in zip((r,g,b),c)]+[a])

if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    layers = {n: render(svg(f()),1200,800) for n,f in (("body",body),("glow",glow),("core",core))}
    for n, im in layers.items():
        for w in (1200, 600, 240):
            (im if w==1200 else im.resize((w,w*2//3), Image.LANCZOS)).save(OUT/f"{n}_{w}.png")
    lit = Image.alpha_composite(Image.alpha_composite(layers["body"], tint(layers["glow"],(64,140,255))), layers["core"])
    lit.save(OUT/"controller_lit.png")
    # app icon: lit controller on a deep tile; small sizes get a tighter, simplified drawing
    tile = render(svg('''<defs><linearGradient id="t" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#2c3a63"/><stop offset="1" stop-color="#121829"/></linearGradient>
<radialGradient id="g" cx=".5" cy=".4" r=".55"><stop offset="0" stop-color="#4b93ff" stop-opacity=".75"/><stop offset="1" stop-color="#4b93ff" stop-opacity="0"/></radialGradient></defs>
<rect x="24" y="24" width="976" height="976" rx="220" fill="url(#t)"/><rect x="24" y="24" width="976" height="976" rx="220" fill="url(#g)"/><rect x="28" y="28" width="968" height="968" rx="216" fill="none" stroke="#86a8f5" stroke-opacity=".45" stroke-width="8"/>''',
        "0 0 1024 1024",1024,1024),1024,1024)
    big = tile.copy(); c = lit.resize((960,640),Image.LANCZOS); big.alpha_composite(c,(32,180))
    small = render(svg(f'''<defs><radialGradient id="g" cx=".5" cy=".38" r=".6"><stop offset="0" stop-color="#7fb4ff"/><stop offset="1" stop-color="#2f7bff"/></radialGradient></defs>
<g transform="translate(-52 10) scale(.94)"><path d="{SHELL}" fill="#f4f7fd"/><path d="{DECK}" fill="#1a2136"/><path d="{PAD}" fill="url(#g)" stroke="#d9e8ff" stroke-width="14"/>
<circle cx="436" cy="470" r="60" fill="#4a5a86"/><circle cx="764" cy="470" r="60" fill="#4a5a86"/><circle cx="922" cy="322" r="52" fill="#aab6d0"/><circle cx="278" cy="322" r="52" fill="#aab6d0"/></g>''',
        "0 -80 1024 1024",1024,1024),1024,1024)
    big.resize((512,512),Image.LANCZOS).save(OUT/"icon_512.png")
    sizes = {s:(small if s<=32 else big).resize((s,s),Image.LANCZOS) for s in (16,20,24,32,48,64,128,256)}
    ims = [sizes[s] for s in sorted(sizes, reverse=True)]
    ims[0].save(OUT.parent.parent/"src/app/app.ico", append_images=ims[1:], sizes=[i.size for i in ims])
    # contact sheet for review
    sh = Image.new("RGBA",(1500,860),(26,32,48,255)); sh.alpha_composite(lit,(0,30)); x=1230
    for s,y in ((256,20),(128,300),(64,450),(48,530),(32,600),(24,650),(16,690)): sh.alpha_composite(sizes[s],(x,y))
    sh.save("/tmp/art.png")
