"""Installer art in the PDA style: python make_installer_art.py <out dir>

package_release.py runs it before ISCC. It draws, from the mod's own sources:

- page_<page>_<n>.png: the background of each wizard page -- the PDA device
  frame (Textures/NGPlus/ui/PDA.tga, cut in nine pieces as PDA_DrawPanel
  does), the step tabs with the page's tab lit, the panel outlines, button,
  checkbox and progress boxes, and the NEW GAME PLUS wordmark. Language-free:
  every text is a label NGPlus.iss puts on top. Three sizes, Setup picks the
  one nearest the window (100 / 150 / 200 % of the 745 x 540 client).
- NGPlus.ico: Setup.exe's icon.
- layout.iss: every box of the drawing as ISPP defines in design pixels
  (994 x 720), so the script places its labels where the boxes are.
- tips.iss: the loading screen tips (locales/ngplus.tsv NGP_Tip_*) as
  [CustomMessages] for the install page.

Layout lives here only: change a box in LAYOUT and both the picture and the
script follow.
"""
import csv
import os
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
MOD = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
FRAME_TGA = os.path.join(MOD, 'Textures', 'NGPlus', 'ui', 'PDA.tga')
TIPS_TSV = os.path.join(MOD, 'locales', 'ngplus.tsv')
FONT = os.path.join(os.environ.get('WINDIR', r'C:\Windows'), 'Fonts', 'bahnschrift.ttf')

DESIGN_W, DESIGN_H = 994, 720
SIZES = [(745, 540), (1118, 810), (1490, 1080)]   # 100 / 150 / 200 % DPI at WizardSizePercent=150

# Colours of the PDA (sampled from the game's PDA Character tab).
OUTSIDE = (10, 12, 10)
SCREEN = (24, 28, 24)
LINE = (70, 86, 74)
TAB_ON, TAB_ON_EDGE, TAB_ON_TICK = (39, 102, 65), (96, 160, 122), (150, 232, 180)
TAB_OFF, TAB_OFF_EDGE, TAB_OFF_TICK = (18, 28, 22), (52, 78, 62), (90, 150, 112)
FIELD, FIELD_EDGE = (14, 18, 15), (60, 76, 64)
TRACK = (25, 49, 39)
ACCENT = (94, 209, 138)

# Design pixels (994 x 720). Boxes are (x0, y0, x1, y1).
LAYOUT = {
    'TabY0': 70, 'TabY1': 108, 'TabX0': 92, 'TabX1': 902, 'TabGap': 10, 'TabCount': 5,
    'BtnY0': 612, 'BtnY1': 652,
    'Cancel': (92, 612, 232, 652), 'Back': (602, 612, 742, 652), 'Next': (762, 612, 902, 652),
    'Mark': (104, 166),                        # wordmark top-left (welcome, finish)
    'Version': (104, 346),                     # version line under the wordmark
    'Found': (396, 136, 902, 592),             # welcome: what Setup found
    'License': (92, 136, 902, 592),
    'LicenseMemo': (110, 178, 884, 528),
    'LicenseCheck': (110, 548, 128, 566),
    'DirPanel': (92, 136, 902, 248),
    'DirEdit': (110, 180, 750, 216),
    'Browse': (764, 178, 884, 218),
    'Check': (92, 264, 902, 592),              # folder: the live check
    'DesktopCheck': (110, 548, 128, 566),
    'Progress': (92, 136, 902, 300),
    'Track': (110, 216, 884, 234),
    'Tip': (92, 316, 902, 592),
    'Done': (396, 136, 902, 592),
    'PlayCheck': (414, 284, 432, 302),
    'GuideCheck': (414, 322, 432, 340),
}

PAGES = {
    # page: (lit tab, panels, buttons, checkboxes, extras)
    'welcome': (0, ['Found'], ['Cancel', 'Next'], [], ['mark']),
    'license': (1, ['License'], ['Cancel', 'Back', 'Next'], ['LicenseCheck'], []),
    'folder': (2, ['DirPanel', 'Check'], ['Cancel', 'Back', 'Next'], ['DesktopCheck'], ['field']),
    'install': (3, ['Progress', 'Tip'], ['Cancel'], [], ['track']),
    'finish': (4, ['Done'], ['Next'], ['PlayCheck', 'GuideCheck'], ['mark']),
}


def font(size, style):
    f = ImageFont.truetype(FONT, size)
    f.set_variation_by_name(style)
    return f


def nine_slice(tex, w, h):
    """PDA_DrawPanel: square 200-texel corners, the middle column a window
    from the texture's centre (the top label and camera keep their shape),
    the side rows stretched."""
    tw, th = tex.size
    c = 200
    s = (h * 0.1953125) / c
    ch = int(round(c * s))
    out = Image.new('RGBA', (w, h), OUTSIDE + (255,))
    mid_w = w - 2 * ch
    win = min(tw - 2 * c, int(round(mid_w / s)))
    cols = [(0, c, 0, ch), ((tw - win) // 2, (tw + win) // 2, ch, mid_w), (tw - c, tw, w - ch, ch)]
    rows = [(0, c, 0, ch), (c, th - c, ch, h - 2 * ch), (th - c, th, h - ch, ch)]
    for u0, u1, x, cw in cols:
        for v0, v1, y, rh in rows:
            out.alpha_composite(tex.crop((u0, v0, u1, v1)).resize((cw, rh), Image.LANCZOS), (x, y))
    return out


class Canvas:
    """Draws in design pixels on an image of any size."""

    def __init__(self, im):
        self.im = im
        self.d = ImageDraw.Draw(im)
        self.k = im.width / float(DESIGN_W)

    def box(self, b):
        k = self.k
        return [int(round(b[0] * k)), int(round(b[1] * k)), int(round(b[2] * k)) - 1, int(round(b[3] * k)) - 1]

    def w(self, px):
        return max(1, int(round(px * self.k)))

    def rect(self, b, fill=None, outline=None, width=1):
        self.d.rectangle(self.box(b), fill=fill, outline=outline, width=self.w(width) if outline else 0)

    def ticks(self, b, col, n=8):
        x0, y0, x1, y1 = self.box(b)
        n, t = self.w(n), self.w(2)
        self.d.line([(x0, y0 + n), (x0, y0), (x0 + n, y0)], fill=col, width=t)
        self.d.line([(x1 - n, y1), (x1, y1), (x1, y1 - n)], fill=col, width=t)

    def button(self, b, on):
        self.rect(b, fill=TAB_ON if on else TAB_OFF, outline=TAB_ON_EDGE if on else TAB_OFF_EDGE)
        self.ticks(b, TAB_ON_TICK if on else TAB_OFF_TICK)


def tab_boxes():
    L = LAYOUT
    n = L['TabCount']
    tw = (L['TabX1'] - L['TabX0'] - L['TabGap'] * (n - 1)) / float(n)
    return [(int(round(L['TabX0'] + i * (tw + L['TabGap']))), L['TabY0'],
             int(round(L['TabX0'] + i * (tw + L['TabGap']) + tw)), L['TabY1']) for i in range(n)]


def wordmark(c, x, y):
    k = c.k
    small = font(int(17 * k), 'SemiBold')
    big = font(int(64 * k), 'Bold Condensed')
    xx = x * k
    for ch in 'FAR CRY':
        c.d.text((xx, y * k), ch, font=small, fill=(210, 214, 210))
        xx += c.d.textlength(ch, font=small) + 5 * k
    c.d.text(((x - 2) * k, (y + 24) * k), 'NEW GAME', font=big, fill=(255, 255, 255))
    c.d.text(((x - 2) * k, (y + 86) * k), 'PLUS', font=big, fill=(255, 255, 255))
    c.rect((x, y + 162, x + 92, y + 166), fill=ACCENT)


def page(name, frame, size):
    lit, panels, buttons, checks, extras = PAGES[name]
    im = frame.copy()
    c = Canvas(im)
    for i, b in enumerate(tab_boxes()):
        c.button(b, i == lit)
    for p in panels:
        c.rect(LAYOUT[p], outline=LINE, width=2)
    for b in buttons:
        c.button(LAYOUT[b], b == 'Next')
    for ch in checks:
        c.rect(LAYOUT[ch], fill=FIELD, outline=ACCENT, width=2)
    if 'mark' in extras:
        wordmark(c, *LAYOUT['Mark'])
    if 'field' in extras:
        x0, y0, x1, y1 = LAYOUT['DirEdit']
        c.rect((x0 - 2, y0 - 2, x1 + 2, y1 + 2), fill=FIELD, outline=FIELD_EDGE)
        c.button(LAYOUT['Browse'], False)
    if 'track' in extras:
        c.rect(LAYOUT['Track'], fill=TRACK)
    return im.convert('RGB')


def icon(out):
    s = 256
    im = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([0, 0, s - 1, s - 1], radius=46, fill=SCREEN + (255,), outline=ACCENT + (255,), width=12)
    f = font(150, 'Bold Condensed')
    bb = d.textbbox((0, 0), 'N+', font=f)
    d.text(((s - (bb[2] - bb[0])) / 2 - bb[0], (s - (bb[3] - bb[1])) / 2 - bb[1] - 10), 'N+', font=f, fill=(255, 255, 255, 255))
    d.rectangle([72, 204, 184, 214], fill=ACCENT + (255,))
    im.save(out, sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])


def write_layout(path):
    lines = ['; Generated by make_installer_art.py: the boxes of the page pictures, in',
             '; design pixels (%d x %d). Do not edit; change LAYOUT there.' % (DESIGN_W, DESIGN_H),
             '#define DesignW %d' % DESIGN_W, '#define DesignH %d' % DESIGN_H]
    for k, v in LAYOUT.items():
        if isinstance(v, tuple):
            for suffix, val in zip(('X0', 'Y0', 'X1', 'Y1'), v):
                lines.append('#define %s%s %d' % (k, suffix, val))
        else:
            lines.append('#define %s %d' % (k, v))
    for i, b in enumerate(tab_boxes()):
        lines.append('#define Tab%dX0 %d' % (i, b[0]))
        lines.append('#define Tab%dX1 %d' % (i, b[2]))
    open(path, 'w', encoding='utf-8-sig', newline='\r\n').write('\n'.join(lines) + '\n')


def write_tips(path):
    rows = [r for r in csv.reader(open(TIPS_TSV, encoding='utf-8'), delimiter='\t')
            if r and r[0].startswith('NGP_Tip_')]
    lines = ['; Generated by make_installer_art.py from locales/ngplus.tsv (NGP_Tip_*).',
             '#define TipCount %d' % len(rows), '[CustomMessages]']
    for lang, col in (('en', 1), ('ru', 2)):
        for i, r in enumerate(rows):
            text = r[col].strip() or r[1].strip()
            lines.append('%s.Tip%d=%s' % (lang, i + 1, text.replace('%', '%%')))
    open(path, 'w', encoding='utf-8-sig', newline='\r\n').write('\n'.join(lines) + '\n')


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    tex = Image.open(FRAME_TGA).convert('RGBA')
    for n, size in enumerate(SIZES):
        frame = nine_slice(tex, *size)
        for name in PAGES:
            page(name, frame, size).save(os.path.join(out, 'page_%s_%d.png' % (name, n)), optimize=True)
    icon(os.path.join(out, 'NGPlus.ico'))
    write_layout(os.path.join(out, 'layout.iss'))
    write_tips(os.path.join(out, 'tips.iss'))
    print('installer art: %d pages x %d sizes -> %s' % (len(PAGES), len(SIZES), out))


if __name__ == '__main__':
    main()
