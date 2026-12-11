"""Generate original Bluetooth glyphs. pip install fonttools shapely"""
from pathlib import Path
import sys
from shapely.geometry import LineString, Point, Polygon
from shapely.geometry.polygon import orient
from shapely.ops import unary_union
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
out=Path(sys.argv[1] if len(sys.argv)>1 else 'bluetooth_icons'); out.mkdir(parents=True,exist_ok=True)
def stroke(points,w=62): return LineString(points).buffer(w/2,cap_style=1,join_style=1,quad_segs=8)
def rune(x=500,s=1):
    def p(coords): return [(x+(a-500)*s,500+(b-500)*s) for a,b in coords]
    return unary_union([stroke(p([(500,100),(500,900),(700,700),(300,300)]),62*s),stroke(p([(300,700),(700,300),(500,100)]),62*s)])
base=rune(); small=rune(410,.82)
slash=stroke([(210,810),(790,190)],72)
shapes={
 'bluetooth':base,
 'bluetooth_connected':unary_union([small,Point(780,500).buffer(56,quad_segs=12),Point(920,500).buffer(35,quad_segs=12)]),
 'bluetooth_off':base.difference(slash.buffer(45)).union(slash),
 'bluetooth_searching':unary_union([small,stroke([(735,625),(785,570),(735,515)],48),stroke([(845,710),(930,570),(845,430)],48)]),
 'bluetooth_transfer':unary_union([rune(325,.68),stroke([(600,640),(910,640),(815,735)],48),stroke([(910,360),(600,360),(695,265)],48)]),
 'bluetooth_audio':unary_union([rune(325,.68),stroke([(710,300),(710,730),(910,790),(910,640),(710,580)],55),Point(650,300).buffer(78,quad_segs=12)])
}
def contours(g):
    for poly in ([g] if g.geom_type=='Polygon' else g.geoms):
        poly=orient(poly,sign=-1)
        for ring in [poly.exterior,*poly.interiors]: yield [(round(x),round(y)) for x,y in list(ring.coords)[:-1]]
def glyph(g):
    pen=TTGlyphPen(None)
    for pts in contours(g):
        pen.moveTo(pts[0]); [pen.lineTo(p) for p in pts[1:]]; pen.closePath()
    return pen.glyph()
glyphs={'.notdef':TTGlyphPen(None).glyph()}; cmap={}; metrics={'.notdef':(1000,0)}; rows=[]
for i,(name,g) in enumerate(shapes.items()):
    cp=0xE020+i; cmap[cp]=name; glyphs[name]=glyph(g); metrics[name]=(1000,round(g.bounds[0])); rows.append((name,cp))
    d=' '.join('M '+' L '.join(f'{x} {1000-y}' for x,y in pts)+' Z' for pts in contours(g))
    (out/(name+'.svg')).write_text(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1000 1000"><path fill="#ffffff" fill-rule="evenodd" d="{d}"/></svg>')
fb=FontBuilder(1000,isTTF=True); fb.setupGlyphOrder(list(glyphs)); fb.setupCharacterMap(cmap); fb.setupGlyf(glyphs); fb.setupHorizontalMetrics(metrics); fb.setupHorizontalHeader(ascent=1000,descent=0); fb.setupNameTable({'familyName':'MeshCore Bluetooth','styleName':'Regular','uniqueFontIdentifier':'MeshCoreBluetooth-Regular-1','fullName':'MeshCore Bluetooth Regular','psName':'MeshCoreBluetooth-Regular'}); fb.setupOS2(sTypoAscender=1000,sTypoDescender=0,usWinAscent=1000,usWinDescent=0); fb.setupPost(); fb.save(out/'meshcore_bluetooth.ttf')
(out/'mapping.txt').write_text('\n'.join(f'{name}: U+{cp:04X} {chr(cp)}' for name,cp in rows),encoding='utf-8')
(out/'IconsBluetooth.h').write_text('#pragma once\n\n'+'\n'.join(f'#define ICON_{name.upper()} "\\u{cp:04X}"' for name,cp in rows)+'\n')
