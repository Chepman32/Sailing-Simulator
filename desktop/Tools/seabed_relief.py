"""Coral Pass bathymetry in metres, shared by the offshore and nearshore mesh bakes."""
from functools import lru_cache
import math

from coastal_layout import CAYS, LAYOUT, relief, shelf_depth, shore_scale, terrain_noise

TYPES = ("Shelf", "Plain", "Hollow", "Trench", "Cave")
HALF_TILE = 80
STEP = 2.5
_SURVEY = {}
for line in LAYOUT.with_name("SeabedSites.inl").read_text().splitlines():
    if line.startswith("SEABED_SITE("):
        x, y, kind = line.removeprefix("SEABED_SITE(").removesuffix(")").split(",")
        _SURVEY[int(x), int(y)] = kind.strip()


def smooth(t):
    t = max(0., min(1., t))
    return t*t*t*(10. + t*(-15. + 6.*t))


def edge_weight(x, y):
    return smooth((HALF_TILE-abs(x))/19.) * smooth((HALF_TILE-abs(y))/19.)


def bowl(x, y):
    # A compact depression with zero slope and curvature at the shoulder.
    return max(0., 1. - x*x - y*y)**3


def depth(kind, x, y):
    edge = edge_weight(x, y)
    ax, ay = math.pi*x/HALF_TILE, math.pi*y/HALF_TILE
    # This low relief lines up in every quarter-turn, even at four-way corners.
    rim = -.23*(math.cos(ax)+math.cos(ay)) + .13*math.cos(2*ax)*math.cos(2*ay)
    swell = terrain_noise(x*.031, y*.033)
    grit = terrain_noise(x*.085, y*.082)
    z = -23.5 + rim + edge*(1.24*swell + .16*grit)
    if kind == "Plain":
        r = math.hypot((x+.12*y)/68., (y-.09*x)/60.)
        return z - edge*(3.55+.28*swell)*smooth((1.14-r)/.58) - edge*.65*swell
    if kind == "Hollow":
        return z - (8.9+.55*swell)*bowl((x+.22*y)/47., (y-.19*x)/35.)
    if kind == "Trench":
        bend = y - 6.5*math.sin(x*.038)
        return z - (19.1+1.05*swell)*bowl(x/65., bend/37.)
    if kind == "Cave":
        return z - (8.1+.15*grit)*bowl((x-3.)/43., y/34.)
    return z


def sediment(kind, x, y):
    gx = (depth(kind,x+.35,y)-depth(kind,x-.35,y))/.7
    gy = (depth(kind,x,y+.35)-depth(kind,x,y-.35))/.7
    rock = .09 + .71*smooth((math.hypot(gx,gy)-.13)/.86)
    return rock + edge_weight(x,y)*.055*terrain_noise(x*.14,y*.13)


@lru_cache(maxsize=None)
def tile_pose(x, y):
    # Sailing::Seabed::Kind/TilePose, using UE's 32-bit HashCombineFast and
    # FRandomStream mantissa. The coastal meshes must meet the actual placed tiles.
    mask = 0xffffffff
    a, b = x & mask, y & mask
    seed = (a ^ (b + 0x9e3779b9 + (a << 6) + (a >> 2)) ^ 0x693bd71b) & mask
    def fraction(s):
        return (((s * 196314165 + 907633515) & mask) >> 9) / 8388608.
    roll = fraction(seed)
    kind = _SURVEY.get((x,y))
    if not kind:
        kind = "Trench" if roll < .014 else "Hollow" if roll < .104 else "Plain" if roll < .334 else "Shelf"
    return kind, int(4*fraction(seed ^ 0x23dd7b41))


def offshore(x, y):
    cell = HALF_TILE*2
    i, j = math.floor(x/cell), math.floor(y/cell)
    kind, turn = tile_pose(i,j)
    u, v = x-(i+.5)*cell, y-(j+.5)*cell
    u, v = ((u,v), (v,-u), (-u,-v), (-v,u))[turn]
    return depth(kind,u,v), sediment(kind,u,v)


def join(upper, rock, lower, sediment_below, band=6.):
    """Round a surface intersection, matching both the grade and sediment of the lower mesh.

    The buried continuation avoids coincident triangles beyond the toe of the slope.
    """
    delta = upper-lower
    if delta >= band:
        return upper, rock
    t = (delta+band)/(2.*band)
    if t < 0.:
        return lower - band*t*t/(1.-t), sediment_below
    return lower + band*t*t, sediment_below + (rock-sediment_below)*smooth(t)


@lru_cache(maxsize=None)
def cay_profile(cay):
    reach = min(cay.length,cay.width)
    start = reach*.42
    z = shelf_depth(reach,start)
    slope = (shelf_depth(reach,start+.02)-shelf_depth(reach,start-.02))/.04
    return reach, z, slope, min(.36,slope)


def cay_shelf(cay, radius):
    reach, start_depth, initial, final = cay_profile(cay)
    along = (radius-1.42)*reach
    if along <= 0.:
        return -shelf_depth(reach,(radius-1)*reach)
    return -start_depth - final*along - (initial-final)*8.*(-math.expm1(-along/8.))


@lru_cache(maxsize=None)
def outer_radius(cay):
    r = 1.86
    while cay_shelf(cay,r) > -56.:
        r += .04
    return r


def coast_support(x, y, count):
    z, stone = offshore(x,y)
    for cay in CAYS[:count]:
        u, v = (x-cay.x)/cay.length, (y-cay.y)/cay.width
        radius = math.hypot(u,v)
        if radius > 1.27*outer_radius(cay):
            continue
        radius /= shore_scale(math.atan2(v,u),cay.phase)
        if radius < 1.:
            top, _, paint = relief(cay,x-cay.x,y-cay.y)
        else:
            top, paint = cay_shelf(cay,radius), 0.
        if top > z-6.:
            z, stone = join(top,paint,z,stone)
    return z, stone
