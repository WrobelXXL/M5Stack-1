"""Erzeugt src/grafik.cpp und dreifach fein web/grafik.cpp: Icons und Schrift als geglättete Bitmaps (8 Bit Deckkraft).

Nur nötig, wenn du ein anderes Icon oder eine andere Schriftgröße willst.
  pip install pillow fonttools
  npm pack @mdi/font @fontsource/inter@5      (danach beide .tgz entpacken)
  python werkzeuge/erzeuge_grafik.py <Ordner mdi/package> <Ordner inter/package>
Icon-Namen: https://pictogrammers.com/library/mdi/
"""
import io, re, sys
from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont

MDI, INTER = sys.argv[1], sys.argv[2]
FEIN = 3   # wie FEIN in web/Dockerfile
ICONS = [  # Name im Code, Name bei MDI, Größe in Pixeln
    ('LICHT_AN', 'lightbulb-on', 24), ('LICHT_AUS', 'lightbulb-outline', 24),
    ('NACHT', 'weather-night', 24), ('TON_AN', 'volume-high', 24), ('TON_AUS', 'volume-off', 24),
    ('ALARM', 'alarm-light', 24), ('ZURUECK', 'arrow-left', 20),
    ('LINKS', 'chevron-left', 24), ('RECHTS', 'chevron-right', 24),
    ('ZAHNRAD', 'cog', 20), ('OK', 'check', 20),
    ('HAKEN_KLEIN', 'check-circle', 18), ('FEHLER_KLEIN', 'alert-circle', 18), ('TON_KLEIN', 'volume-high', 16), ('BLITZ', 'lightning-bolt', 12),
    ('POWER', 'power', 32), ('POWER_KLEIN', 'power', 18), ('HAKEN', 'check', 32),
    ('UHR', 'timer-outline', 24), ('INFO', 'information-outline', 24),
    ('WLAN', 'wifi', 32), ('UPDATE', 'cloud-download', 32), ('KAMERA', 'cctv', 32), ('FEHLER', 'alert', 32),
]
SCHRIFTEN = [('TITEL', 600, 18), ('FETT', 600, 15), ('NORMAL', 500, 15), ('KLEIN', 500, 13)]
ZEICHEN = [chr(c) for c in range(32, 127)] + list('ÄÖÜäöüß°·×–…')

def erzeuge(ziel, fein):
    css = open(MDI + '/css/materialdesignicons.css', encoding='utf-8').read()
    aus = ['// Automatisch erzeugt von werkzeuge/erzeuge_grafik.py - nicht von Hand ändern',
           '// Icons: Material Design Icons (pictogrammers.com), Apache-Lizenz 2.0',
           '// Schrift: Inter (rsms.me/inter), SIL Open Font License 1.1',
           '#include "ui.h"', '', 'namespace ui {', '']

    def daten(name, b):
        zeilen = [','.join(map(str, b[i:i + 32])) for i in range(0, len(b), 32)]
        aus.append(f'static const uint8_t {name}[] = {{\n' + ',\n'.join(zeilen or ['0']) + '};')

    for name, mdi, px in ICONS:
        px *= fein
        code = int(re.search(r'\.mdi-' + re.escape(mdi) + r'::before\s*\{\s*content:\s*"\\([0-9A-Fa-f]+)"', css).group(1), 16)
        # Vierfach größer zeichnen und verkleinern: saubere Kanten ohne Hinting-Fehler
        f = ImageFont.truetype(MDI + '/fonts/materialdesignicons-webfont.ttf', px * 4)
        gross = Image.new('L', (px * 4, px * 4), 0)
        ImageDraw.Draw(gross).text((px * 2, px * 2), chr(code), 255, font=f, anchor='mm')
        daten('i_' + name, gross.resize((px, px), Image.Resampling.BOX).tobytes())
        aus.append(f'const Symbol ICON_{name} = {{ {px}, {px}, i_{name} }};\n')

    for name, gewicht, px in SCHRIFTEN:
        px *= fein
        t = TTFont(f'{INTER}/files/inter-latin-{gewicht}-normal.woff'); t.flavor = None
        puffer = io.BytesIO(); t.save(puffer); puffer.seek(0)
        f = ImageFont.truetype(puffer, px, layout_engine=ImageFont.Layout.BASIC)
        bits, glyphen = b'', []
        for z in ZEICHEN:
            assert ord(z) in t.getBestCmap(), z
            x0, y0, x1, y1 = f.getbbox(z, anchor='ls')
            b, h = max(0, x1 - x0), max(0, y1 - y0)
            if b and h:
                bild = Image.new('L', (b, h), 0)
                ImageDraw.Draw(bild).text((-x0, -y0), z, 255, font=f, anchor='ls')
                roh = bild.tobytes()
            else: b = h = 0; roh = b''
            glyphen.append(f'{{{ord(z)},{b},{h},{x0},{y0},{round(f.getlength(z))},{len(bits)}}}')
            bits += roh
        daten('s_' + name, bits)
        aus.append(f'static const Glyphe g_{name}[] = {{\n' + ',\n'.join(glyphen) + '};')
        aus.append(f'const Schrift SCHRIFT_{name} = {{ {len(glyphen)}, {round(px * 0.727)}, g_{name}, s_{name} }};\n')

    aus.append('}  // namespace ui')
    open(ziel, 'w', encoding='utf-8', newline='\n').write('\n'.join(aus) + '\n')
    print(ziel, 'geschrieben')


erzeuge('src/grafik.cpp', 1)
erzeuge('web/grafik.cpp', FEIN)
