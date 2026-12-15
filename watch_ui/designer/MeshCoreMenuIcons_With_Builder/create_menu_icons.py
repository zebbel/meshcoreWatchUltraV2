"""Build the supplied menu SVGs into a local TTF. pip install fonttools 'shapely>=2'"""
from pathlib import Path
import sys
import math
import re
import xml.etree.ElementTree as ET
from shapely.geometry import LineString, Point, Polygon
from shapely.geometry.polygon import orient
from shapely.ops import unary_union
from shapely import affinity
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.pens.basePen import BasePen
from fontTools.svgLib.path import parse_path

ROOT = Path(__file__).resolve().parent
NAMES = ['messages', 'contacts', 'mesh', 'gps', 'settings', 'statistics',
         'activity', 'compass', 'device_info', 'bluetooth', 'battery', 'shutdown']
COLORS = ['#60a5fa','#4ade80','#c084fc','#fbbf24','#cbd5e1','#2dd4bf',
          '#fb923c','#f87171','#94a3b8','#60a5fa','#4ade80','#f87171']
START = 0xE000

class FlattenPen(BasePen):
    """Flatten SVG curves to fine polylines before expanding their strokes."""
    def __init__(self):
        super().__init__(None)
        self.paths = []
        self.points = []
    def _moveTo(self, p):
        self._endPath()
        self.points = [p]
    def _lineTo(self, p):
        self.points.append(p)
    def _curveToOne(self, p1, p2, p3):
        p0 = self.points[-1]
        for i in range(1, 33):
            t = i / 32
            s = 1-t
            self.points.append(tuple(s**3*p0[k]+3*s*s*t*p1[k]+3*s*t*t*p2[k]+t**3*p3[k] for k in (0,1)))
    def _qCurveToOne(self, p1, p2):
        p0 = self.points[-1]
        for i in range(1, 33):
            t = i / 32
            self.points.append(tuple((1-t)**2*p0[k]+2*(1-t)*t*p1[k]+t*t*p2[k] for k in (0,1)))
    def _closePath(self):
        if self.points:
            self.points.append(self.points[0])
        self._endPath()
    def _endPath(self):
        if self.points:
            self.paths.append(self.points)
        self.points = []

def outline(points, width):
    if len(set(points)) < 2:
        return Point(points[0]).buffer(width/2, quad_segs=12)
    return LineString(points).buffer(width/2, cap_style=1, join_style=1, quad_segs=12)

def shape(element, width):
    tag = element.tag.rsplit('}', 1)[-1]
    a = element.attrib
    n = lambda key, default=0: float(a.get(key, default))
    if tag == 'path':
        pen = FlattenPen()
        parse_path(a['d'], pen)
        pen._endPath()
        g = unary_union([outline(p, width) for p in pen.paths])
    elif tag in ('circle', 'ellipse'):
        rx = n('r') if tag == 'circle' else n('rx')
        ry = n('r') if tag == 'circle' else n('ry')
        cx, cy = n('cx'), n('cy')
        pts = [(cx+rx*math.cos(2*math.pi*i/160), cy+ry*math.sin(2*math.pi*i/160)) for i in range(160)]
        g = outline(pts+[pts[0]], width)
    elif tag == 'rect':
        x,y,w,h = (n(k) for k in ('x','y','width','height'))
        r = min(n('rx'), w/2, h/2)
        if r:
            pts = []
            for cx,cy,start in [(x+w-r,y+r,-90),(x+w-r,y+h-r,0),(x+r,y+h-r,90),(x+r,y+r,180)]:
                pts += [(cx+r*math.cos(math.radians(start+i*90/24)),cy+r*math.sin(math.radians(start+i*90/24))) for i in range(25)]
        else:
            pts = [(x,y),(x+w,y),(x+w,y+h),(x,y+h)]
        g = outline(pts+[pts[0]], width)
    else:
        raise ValueError(f'Unsupported SVG element: {tag}')
    transform = a.get('transform', '')
    if transform:
        m = re.fullmatch(r'(rotate|translate)\(([^)]+)\)', transform)
        if not m:
            raise ValueError(f'Unsupported transform: {transform}')
        args = [float(v) for v in re.split(r'[ ,]+', m[2].strip())]
        if m[1] == 'rotate' and len(args) in (1,3):
            g = affinity.rotate(g,args[0],origin=tuple(args[1:]) if len(args)==3 else (0,0))
        elif m[1] == 'translate' and len(args) in (1,2):
            g = affinity.translate(g,args[0],args[1] if len(args)==2 else 0)
        else:
            raise ValueError(transform)
    return g

def load_svg(path):
    root = ET.parse(path).getroot()
    if root.attrib.get('viewBox') != '0 0 24 24':
        raise ValueError(f'Expected 24x24 SVG: {path}')
    width = float(root.attrib['stroke-width'])
    g = unary_union([shape(child,width) for child in root])
    # Fit the shared 24-unit canvas inside 1000 font units. Flip SVG Y.
    g = affinity.scale(g, 900/24, -900/24, origin=(0,0))
    return affinity.translate(g,50,950)

def glyph(g):
    pen = TTGlyphPen(None)
    for p in ([g] if g.geom_type == 'Polygon' else g.geoms):
        p = orient(p,sign=-1)
        for ring in [p.exterior,*p.interiors]:
            pts = [(round(x),round(y)) for x,y in list(ring.coords)[:-1]]
            pts = [v for i,v in enumerate(pts) if i==0 or v != pts[i-1]]
            if len(set(pts)) < 3:
                continue
            pen.moveTo(pts[0])
            for v in pts[1:]: pen.lineTo(v)
            pen.closePath()
    return pen.glyph()

def main():
    out = Path(sys.argv[1]) if len(sys.argv)>1 else ROOT/'menu_icons'
    out.mkdir(parents=True,exist_ok=True)
    glyphs = {'.notdef': TTGlyphPen(None).glyph()}
    cmap = {}
    metrics = {'.notdef': (1000,0)}
    for i,name in enumerate(NAMES):
        g = load_svg(ROOT/'svg'/f'{name}.svg')
        glyphs[name] = glyph(g)
        metrics[name] = (1000,round(g.bounds[0]))
        cmap[START+i] = name
    fb = FontBuilder(1000,isTTF=True)
    fb.setupGlyphOrder(list(glyphs)); fb.setupCharacterMap(cmap)
    fb.setupGlyf(glyphs); fb.setupHorizontalMetrics(metrics)
    fb.setupHorizontalHeader(ascent=1000,descent=0)
    fb.setupNameTable({'familyName':'MeshCore Menu','styleName':'Regular',
        'uniqueFontIdentifier':'MeshCoreMenu-Regular-1','fullName':'MeshCore Menu Regular',
        'psName':'MeshCoreMenu-Regular'})
    fb.setupOS2(sTypoAscender=1000,sTypoDescender=0,usWinAscent=1000,usWinDescent=0)
    fb.setupPost(); fb.save(out/'meshcore_menu.ttf')
    write_mapping(out)
    print(f'Created {out / "meshcore_menu.ttf"} ({len(cmap)} icons)')

def write_mapping(out):
    (out/'mapping.txt').write_text('EEZ Studio ranges: 0xE000-0xE00B\n'
        'Decimal range: 57344-57355\nReserved menu range: 0xE000-0xE00F (separate font)\n\n'+
        '\n'.join(f'{name}: U+{START+i:04X} {chr(START+i)}  {COLORS[i]}' for i,name in enumerate(NAMES))+'\n',encoding='utf-8')
    (out/'IconsMenu.h').write_text('#pragma once\n\n'+'\n'.join(
        f'#define ICON_MENU_{name.upper()} "\\u{START+i:04X}"' for i,name in enumerate(NAMES))+'\n',encoding='utf-8')

if __name__ == '__main__':
    main()
