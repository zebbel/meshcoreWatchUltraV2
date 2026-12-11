"""Generate 22 original battery glyphs and SVGs. pip install fonttools shapely"""
from pathlib import Path
from shapely.geometry import box, Polygon
from shapely.geometry.polygon import orient
from shapely.ops import unary_union
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
import sys
out=Path(sys.argv[1] if len(sys.argv)>1 else 'battery_icons'); out.mkdir(parents=True,exist_ok=True)
def rounded(x0,y0,x1,y1,r):
    return box(x0+r,y0+r,x1-r,y1-r).buffer(r,quad_segs=5)
def shape(p,charging):
    outline=rounded(220,100,780,870,65).difference(rounded(275,155,725,815,20))
    base=unary_union([outline,box(405,870,595,960)])
    fill=box(305,185,695,185+600*p/100) if p else Polygon()
    if charging:
        bolt=Polygon([(530,780),(365,475),(490,475),(440,220),(645,555),(510,555)])
        # Cut a clearance around the bolt so it remains visible at every level.
        fill=fill.difference(bolt.buffer(32,join_style=2))
        base=base.union(bolt)
    return base.union(fill)
def contours(g):
    for poly in ([g] if g.geom_type=='Polygon' else g.geoms):
        poly=orient(poly,sign=-1.0)
        for ring in [poly.exterior,*poly.interiors]:
            yield [(round(x),round(y)) for x,y in list(ring.coords)[:-1]]
def glyph(g):
    pen=TTGlyphPen(None)
    for pts in contours(g):
        pen.moveTo(pts[0]); [pen.lineTo(p) for p in pts[1:]]; pen.closePath()
    return pen.glyph()
def svg(g):
    d=' '.join('M '+' L '.join(f'{x} {1000-y}' for x,y in pts)+' Z' for pts in contours(g))
    return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1000 1000"><path fill="#ffffff" fill-rule="evenodd" d="{d}"/></svg>'
glyphs={'.notdef':TTGlyphPen(None).glyph()}; cmap={}; names=['.notdef']; rows=[]
for charging in (False,True):
    for p in range(0,101,10):
        name=('charging' if charging else 'battery')+f'_{p:03d}'; cp=0xE000+(0x10 if charging else 0)+p//10; g=shape(p,charging)
        names.append(name); glyphs[name]=glyph(g); cmap[cp]=name
        (out/(name+'.svg')).write_text(svg(g)); rows.append((name,cp))
fb=FontBuilder(1000,isTTF=True); fb.setupGlyphOrder(names); fb.setupCharacterMap(cmap); fb.setupGlyf(glyphs); fb.setupHorizontalMetrics({n:(1000,220 if n!='.notdef' else 0) for n in names}); fb.setupHorizontalHeader(ascent=1000,descent=0); fb.setupNameTable({'familyName':'MeshCore Battery','styleName':'Regular','uniqueFontIdentifier':'MeshCoreBattery-Regular-1','fullName':'MeshCore Battery Regular','psName':'MeshCoreBattery-Regular'}); fb.setupOS2(sTypoAscender=1000,sTypoDescender=0,usWinAscent=1000,usWinDescent=0); fb.setupPost(); fb.save(out/'meshcore_battery.ttf')
(out/'mapping.txt').write_text('EEZ Studio ranges: 0xE000-0xE00A,0xE010-0xE01A\nReserved battery range: 0xE000-0xE01F\n\n'+'\n'.join(f'{name}: U+{cp:04X} {chr(cp)}' for name,cp in rows)+'\n',encoding='utf-8')
(out/'IconsBattery.h').write_text('#pragma once\n\n'+'\n'.join(f'#define ICON_{name.split("_")[0].upper()}_{int(name.split("_")[1])} "'+chr(92)+f'u{cp:04X}"' for name,cp in rows)+'\n')
