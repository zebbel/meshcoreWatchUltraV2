"""Generate original GPS glyphs. pip install fonttools shapely"""
from pathlib import Path
import sys
from shapely.geometry import LineString, Point, Polygon
from shapely.geometry.polygon import orient
from shapely.ops import unary_union
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
out=Path(sys.argv[1] if len(sys.argv)>1 else 'gps_icons'); out.mkdir(parents=True,exist_ok=True)
def stroke(points,w=62): return LineString(points).buffer(w/2,cap_style=1,join_style=1,quad_segs=8)
def ring(r=255,w=65,x=500,y=500):
    p=Point(x,y); return p.buffer(r+w/2,quad_segs=24).difference(p.buffer(r-w/2,quad_segs=24))
base=unary_union([ring(),stroke([(500,795),(500,925)]),stroke([(500,75),(500,205)]),stroke([(75,500),(205,500)]),stroke([(795,500),(925,500)])])
slash=stroke([(190,820),(810,180)],72)
# Searching: interrupted target and four acquisition ticks.
search=base.difference(Point(500,500).buffer(150)).difference(Polygon([(500,500),(1000,1000),(0,1000)]))
search=unary_union([search,stroke([(320,810),(420,810)],60),stroke([(580,810),(680,810)],60)])
pin=unary_union([Point(500,650).buffer(245,quad_segs=24),Polygon([(290,530),(710,530),(500,100)])]).difference(Point(500,650).buffer(105,quad_segs=20))
# Satellite dish with radio waves.
import math
def arc(cx,cy,r,a,b): return stroke([(cx+r*math.cos(math.radians(t)),cy+r*math.sin(math.radians(t))) for t in range(a,b+1,3)],55)
dish=unary_union([arc(480,600,290,185,275),stroke([(290,390),(660,760)],65),stroke([(470,420),(650,240),(780,240)],65),Point(650,760).buffer(48),arc(650,760,140,5,85),arc(650,760,240,5,85)])
shapes={
 'gps':base,
 'gps_fix':base.union(Point(500,500).buffer(110,quad_segs=20)),
 'gps_off':base.difference(slash.buffer(42)).union(slash),
 'gps_searching':search,
 'gps_location':pin,
 'gps_satellite':dish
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
    cp=0xE030+i; cmap[cp]=name; glyphs[name]=glyph(g); metrics[name]=(1000,round(g.bounds[0])); rows.append((name,cp))
    d=' '.join('M '+' L '.join(f'{x} {1000-y}' for x,y in pts)+' Z' for pts in contours(g))
    (out/(name+'.svg')).write_text(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1000 1000"><path fill="#ffffff" fill-rule="evenodd" d="{d}"/></svg>')
fb=FontBuilder(1000,isTTF=True); fb.setupGlyphOrder(list(glyphs)); fb.setupCharacterMap(cmap); fb.setupGlyf(glyphs); fb.setupHorizontalMetrics(metrics); fb.setupHorizontalHeader(ascent=1000,descent=0); fb.setupNameTable({'familyName':'MeshCore GPS','styleName':'Regular','uniqueFontIdentifier':'MeshCoreGPS-Regular-1','fullName':'MeshCore GPS Regular','psName':'MeshCoreGPS-Regular'}); fb.setupOS2(sTypoAscender=1000,sTypoDescender=0,usWinAscent=1000,usWinDescent=0); fb.setupPost(); fb.save(out/'meshcore_gps.ttf')
(out/'mapping.txt').write_text('EEZ Studio ranges: 0xE030-0xE035\nReserved GPS range: 0xE030-0xE03F\n\n'+'\n'.join(f'{name}: U+{cp:04X} {chr(cp)}' for name,cp in rows)+'\n',encoding='utf-8')
(out/'IconsGPS.h').write_text('#pragma once\n\n'+'\n'.join(f'#define ICON_{name.upper()} "\\u{cp:04X}"' for name,cp in rows)+'\n')
