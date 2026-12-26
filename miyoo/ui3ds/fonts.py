# Outline fonts for the menus, cut down to the letters the game uses -> dist/v3/data/gfx/font*.ttf
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer
from fontTools import subset
import shutil
for src, axes, out in (('Fredoka', {'wght': 600, 'wdth': 92}, 'font'), ('Nunito', {'wght': 800}, 'font_small')):
    f = instancer.instantiateVariableFont(TTFont(f'miyoo/fonts/{src}.ttf'), axes)
    s = subset.Subsetter(subset.Options(layout_features=[], hinting=False, notdef_outline=True))
    s.populate(unicodes=[*range(32, 0x180), *range(0x2010, 0x2040), 0x20AC, 0x2122, 0x2190, 0x2191, 0x2192, 0x2193, 0x2212, 0x2264, 0x2265])
    s.subset(f); f.save(f'dist/v3/data/gfx/{out}.ttf')
    c = f.getBestCmap(); print(out, len(c), 'letters; missing', [x for x in '¡¿·×…—áéíóúñÑüÉ’“”→←' if ord(x) not in c])
for n in ('fredoka', 'nunito'): shutil.copy(f'miyoo/fonts/OFL-{n}.txt', 'dist/v3/data/gfx/')
