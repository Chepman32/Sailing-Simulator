"""Bake the shared Meridian Island coastal field, terrain and placement data in Blender."""

import json
import math
from pathlib import Path
import sys

import bpy
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from coastal_geometry import Mesh, clear_scene, export
import coastal_geometry
from meridian_skyline import bay_buildings, towers
from seabed_relief import CAYS, coast_support, join

DESKTOP = Path(__file__).resolve().parents[1]
WORK = DESKTOP / "Saved/MegaIsland"
SOURCE = DESKTOP / "Tools/data/MegaIslandLayout.json"
DATA = DESKTOP / "Content/MegaIsland/Data"
WIDTH, CELL = 1024, 2
FIRST = -(WIDTH - 1) * CELL / 2


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def coastline(layout):
    points = np.asarray(layout["coast"], dtype=float)
    hard = set(layout["engineeringEdges"])
    coast = []
    for i, a in enumerate(points):
        b = points[(i + 1) % len(points)]
        coast.append(a)
        if i in hard:
            continue
        # Keep the corners at the walls and limit the departure from the survey line.
        tangent_a = b - a if (i - 1) % len(points) in hard else (b - points[i - 1]) * .5
        tangent_b = b - a if (i + 1) % len(points) in hard else (points[(i + 2) % len(points)] - a) * .5
        for t in (.25, .5, .75):
            offset = t * (1 - t) * ((1 - t) * (tangent_a - (b - a)) - t * (tangent_b - (b - a)))
            coast.append(np.clip(a + (b - a) * t + offset * min(1, 8 / max(.001, np.linalg.norm(offset))),
                                 points.min(0), points.max(0)))
    return np.asarray(coast)


def distance_to_polyline(u, v, vertices, closed=False):
    best = np.full(np.broadcast_shapes(u.shape, v.shape), np.inf)
    height = np.zeros_like(best)
    inside = np.zeros_like(best, dtype=bool)
    pairs = zip(vertices, np.roll(vertices, -1, axis=0)) if closed else zip(vertices[:-1], vertices[1:])
    for a, b in pairs:
        dx, dy = b[:2] - a[:2]
        x, y = u - a[0], v - a[1]
        t = np.clip((x * dx + y * dy) / (dx * dx + dy * dy), 0, 1)
        distance = (x - t * dx)**2 + (y - t * dy)**2
        if len(a) == 3:
            height = np.where(distance < best, a[2] + t * (b[2] - a[2]), height)
        if closed and dy:
            inside ^= ((y < 0) != (y < dy)) & (x < dx * y / dy)
        best = np.minimum(best, distance)
    return np.where(inside, -1., 1.) * np.sqrt(best), height


def road_sections(road):
    nodes = np.asarray(road["nodes"], dtype=float)
    loop = road.get("loop", False)
    result = []
    for i, b in enumerate(nodes):
        if not loop and i in (0, len(nodes)-1):
            result.append(b)
            continue
        a, c = nodes[i-1], nodes[(i+1) % len(nodes)]
        p = b + (a-b) * min(.24, 14 / math.dist(a[:2], b[:2]))
        q = b + (c-b) * min(.24, 14 / math.dist(b[:2], c[:2]))
        for t in np.linspace(0, 1, 6):
            result.append((1-t)**2 * p + 2*t*(1-t)*b + t*t*q)
    if loop:
        result.append(result[0])
    dense = []
    for a, b in zip(result[:-1], result[1:]):
        count = max(1, math.ceil(math.dist(a[:2], b[:2]) / 6))
        dense.extend(a+(b-a)*i/count for i in range(count))
    return np.asarray([*dense, result[-1]])


def fields(layout, rim, roads):
    coords = FIRST + np.arange(WIDTH) * CELL
    u, v = np.meshgrid(coords, coords, sparse=True)
    d, _ = distance_to_polyline(u, v, rim, closed=True)
    inside = np.maximum(0, -d)
    edge = smooth(-410,-382,u) * (1-smooth(-134,-93,u)) * smooth(-474,-434,v) * (1-smooth(-284,-268,v))
    cargo = smooth(-122,-105,u) * (1-smooth(106,124,u)) * smooth(-436,-398,v) * (1-smooth(-380,-350,v))
    hard = np.maximum(edge, cargo)
    # Two high crests leave a lower saddle behind Meridian Tower from the sea.
    ridge = 160 * np.exp(-((u+313)/247)**2 - ((v-383)/153)**2)
    ridge += 151 * np.exp(-((u-411)/256)**2 - ((v-420)/151)**2)
    ridge += 69 * np.exp(-((u-46)/257)**2 - ((v-570)/110)**2)
    folds = (3*np.sin(u*.023+v*.034)*np.cos(v*.017)+2*np.sin(u*.067-v*.024))*smooth(190,390,v)
    elevation = (4.8 + .027*np.maximum(0, v+330) + ridge + folds)*smooth(0,49,inside) + .082*np.minimum(inside,13)
    quay = smooth(-389,-382,u) * (1-smooth(-134,-125,u)) * smooth(-300,-289,v) * (1-smooth(-262,-234,v))
    elevation = elevation*(1-quay) + 2.28*quay
    cargo_pad = smooth(-124,-107,u) * (1-smooth(106,127,u)) * smooth(-411,-395,v) * (1-smooth(-332,-301,v))
    elevation = elevation*(1-cargo_pad) + 2.92*cargo_pad
    for x, y, w, length, z in layout["squares"]:
        border = np.maximum(abs(u-x)-w/2, abs(v-y)-length/2)
        blend = 1-smooth(0,12,border)
        elevation = elevation*(1-blend) + (z-.09)*blend
    best = np.full_like(d, np.inf)
    target = elevation.copy()
    hill_limit = np.full_like(d, np.inf)
    # The ring and park trail cross two tall ridges. Grade the surrounding
    # hillside to a natural cut slope before levelling the narrow road verge.
    hillside = smooth(158.,230.,v)
    side_slope = .84+.09*np.sin(u*.026+v*.012)+.06*np.cos(v*.032-u*.009)
    for road, vertices in zip(layout["roads"], roads):
        if road.get("onDeck"):
            continue
        # Keep the field computation local to each polyline, with a graded verge.
        crosses_hills = vertices[:,1].max()>158.
        extent = road["width"]/2 + (195 if crosses_hills else 15)
        xx = np.flatnonzero((coords >= vertices[:,0].min()-extent) & (coords <= vertices[:,0].max()+extent))
        yy = np.flatnonzero((coords >= vertices[:,1].min()-extent) & (coords <= vertices[:,1].max()+extent))
        window = np.ix_(yy,xx)
        # Use the original spline samples. Subdividing straight sections changes no profile.
        distance, grade = distance_to_polyline(coords[xx][None,:], coords[yy][:,None], vertices)
        distance -= road["width"]/2 + (0 if road.get("walk") else 2.4)
        if crosses_hills:
            cut = grade + side_slope[window]*np.maximum(0.,distance)
            hill_limit[window] = np.minimum(hill_limit[window],cut)
        wins = distance < best[window]
        target[window] = np.where(wins, grade - .10, target[window])
        best[window] = np.minimum(best[window], distance)
    excess = np.maximum(0.,elevation-hill_limit)
    elevation -= hillside*smooth(0.,10.,excess)*excess
    verge = 1-smooth(0,11,best)
    elevation = elevation*(1-verge) + target*verge
    for name,x,y,w,length,*_ in layout["buildings"]:
        if name not in layout["platforms"]:
            continue
        border = np.maximum(abs(u-x)-w/2-.65, abs(v-y)-length/2-.55)
        weight = 1-smooth(0,9,border)
        elevation = elevation*(1-weight) + layout["platforms"][name]*weight
    depth = np.maximum(0,d)
    depth = depth/12 + (25-depth/12)*smooth(18,122,depth)
    passage = smooth(-671,-530,v) * smooth(-413,-381,u) * (1-smooth(-135,-109,u))
    dredge = 21 - 12*smooth(-685,-520,v) - 2*smooth(-493,-384,v) - 2.25*smooth(-327,-292,v)
    depth = depth*(1-passage) + dredge*passage
    shipping = smooth(-123,-105,u) * (1-smooth(104,124,u)) * smooth(-655,-545,v) * (1-smooth(-343,-325,v))
    depth = np.maximum(depth, 13.5*shipping)
    # Shallow scour and sediment banks on the surveyed dredged bed. Keep the
    # charted minimum clearance, and ease the relief away at the tidal edge.
    scour = .5+.5*np.sin(.093*u+.051*v+1.4*np.sin(.036*v))*np.cos(.081*v-.037*u)
    banks = .5+.5*np.sin(.21*v+.07*u+1.1*np.cos(.065*u))
    cut = np.maximum(passage, shipping) * (1-smooth(-294,-274,v)) * smooth(.65,3.4,depth) * smooth(1.,6.,d)
    depth += cut*(.13+.58*smooth(5.,7.5,depth))*(.73*scour+.27*banks)
    gain = 1 - smooth(-660,-515,v)*smooth(-445,-382,u)*(1-smooth(-135,-100,u)) * (.43 + .39*smooth(-520,-355,v))
    wave_distance = d + 39 * hard * smooth(-4,0,d)
    # Elevation, effective wave distance, wave transmission, field coverage.
    coverage = (1-smooth(155,195,d)) * (1-smooth(955,1018,np.maximum(abs(u),abs(v))))
    return np.stack((np.where(d <= 0, elevation, -depth), wave_distance, gain, coverage), axis=-1).astype('<f2'), d, hard


def sample(field, u, v):
    x, y = (u-FIRST)/CELL, (v-FIRST)/CELL
    i, j = int(x), int(y)
    a, b, c, d = (float(field[j+iy,i+ix,0]) for ix,iy in ((0,0),(1,0),(0,1),(1,1)))
    return ((a*(1-x+i)+b*(x-i))*(1-y+j)+(c*(1-x+i)+d*(x-i))*(y-j))


def offshore_margin(field, distance, origin):
    # Keep the coastal field used by the yacht at the visible floor. Only the mesh's
    # continuation goes underneath the offshore tiles, before a district patch ends.
    draw = field[:,:,0].astype(np.float32)
    coords = FIRST + np.arange(WIDTH)*CELL
    u,v = np.meshgrid(coords,coords,sparse=True)
    visitor_lane = (1-smooth(48.,93.,abs(u+258.)))*smooth(-715.,-589.,v)*(1-smooth(-375.,-295.,v))
    freight_lane = (1-smooth(86.,126.,abs(u)))*smooth(-672.,-545.,v)*(1-smooth(-345.,-290.,v))
    fairway = np.maximum(visitor_lane,freight_lane)
    d = np.maximum(0.,distance-65.)
    draw -= .65*d*smooth(0.,36.,d)*(1-fairway)
    relevant = (distance > 48.) & (distance < 195.)
    for row,col in zip(*np.nonzero(relevant)):
        x, y = origin[0]+FIRST+col*CELL, origin[1]+FIRST+row*CELL
        support, sediment = coast_support(x,y,len(CAYS))
        z, _ = join(float(draw[row,col]),0.,support,sediment)
        # The entrance between the two breakwaters and the cargo fairway have
        # surveyed bed profiles that remain above the deep offshore tiles.
        planned = float(field[row,col,0])
        weight = fairway[row,col]
        z += (planned-z)*weight
        draw[row,col] = z
        field[row,col,0] = max(z,support)
    draw[distance >= 195.] = -65.
    return draw


def terrain(field, distance, hard, draw):
    # Retain the same sampled height at tile borders and use world-size UVs.
    names = []
    dy, dx = np.gradient(draw,CELL,CELL)
    for y in range(0, WIDTH-1, 128):
        for x in range(0, WIDTH-1, 128):
            if distance[y:y+129,x:x+129].min() >= 128:
                continue
            mesh = Mesh()
            normals = []
            name = f"Terrain_{x//128}_{y//128}"
            rows = list(range(y, min(y+129, WIDTH), 2))
            cols = list(range(x, min(x+129, WIDTH), 2))
            for row in rows:
                for col in cols:
                    u, v = FIRST + col*CELL, FIRST + row*CELL
                    h = float(draw[row,col])
                    grain = .55*math.sin(.15*u+.21*v)*math.cos(.11*u-.091*v)
                    grass = float(smooth(1.1,4.5,h)) * (1-.73*hard[row,col])
                    if -270 < v < 235 and -607 < u < 624:
                        grass *= .50
                    rock = float(smooth(42,124,h+grain*24))
                    mesh.vertex((u,-v,h),(u/5,-v/5),(rock,grass,0,1))
                    if h < 0.:
                        nx,ny = -float(dx[row,col]),float(dy[row,col])
                        length = math.sqrt(1.+nx*nx+ny*ny)
                        normals.append((nx/length,ny/length,1./length))
                    else:
                        normals.append((0.,0.,0.))
            stride = len(cols)
            for row in range(len(rows)-1):
                for col in range(stride-1):
                    i = row*stride+col
                    mesh.face((i,i+stride,i+1))
                    mesh.face((i+1,i+stride,i+stride+1))
            clear_scene()
            export(name,[mesh.create(name,["MeridianGround"],normals=normals)])
            names.append(name)
    return names


def header(layout, rim, field, roads, tiles):
    out = ["// Generated by desktop/Tools/bake_mega_island.py from MegaIslandLayout.json.",
           f"inline const FVector2D OriginM({layout['origin'][0]}, {layout['origin'][1]});",
           f"constexpr int32 FieldWidth = {WIDTH};", f"constexpr double FieldFirstM = {FIRST};",
           f"constexpr double FieldCellM = {CELL};", "constexpr int32 CoastRow = 7;"]

    def array(type_, name, items):
        declaration = {"double":"constexpr double", "const TCHAR*":"const TCHAR* const"}.get(type_,f"const {type_}")
        out.append(f"inline {declaration} {name}[] = {{")
        out.extend(f"    {item}," for item in items)
        out.append("};")

    def row(values):
        return "{" + ", ".join(json.dumps(v) if isinstance(v,str) else f"{v:.3f}" for v in values) + "}"

    def named(values):
        return '{TEXT(' + json.dumps(values[0]) + '), ' + row(values[1:]) + '}'

    array("FVector2D", "Coast", map(row, rim))
    # The soft shore barrier follows the surveyed -2 m contour. At engineered edges
    # keep the exact land outline, so a berth remains reachable at walking speed.
    keel = []
    for i, a in enumerate(rim):
        edges = [a-rim[i-1], rim[(i+1)%len(rim)]-a]
        normal = sum(np.array([e[1],-e[0]]) / np.linalg.norm(e) for e in edges)
        normal /= np.linalg.norm(normal)
        amount = next((d for d in range(0,33) if sample(field,*(a+normal*d)) < -2),32)
        keel.append(a+normal*amount)
    array("FVector2D", "KeelCoast", map(row, keel))
    array("FVector2D", "Approach", map(row, layout["approach"]))
    array("FBreakwater", "Breakwaters", ("{"+row(b[:2])+", "+row(b[2:4])+f", {b[4]}}}" for b in layout["breakwaters"]))
    array("double", "BerthU", map(str, layout["berths"]))
    out.append(f"constexpr double QuayV = {layout['quay'][0]}, QuayZ = {layout['quay'][1]};")
    for i, nodes in enumerate(roads):
        array("FVector", f"Road{i}", map(row,nodes))
    array("FRoad", "Roads", ('{TEXT('+json.dumps(r['name'])+f'), Road{i}, UE_ARRAY_COUNT(Road{i}), {r["width"]}, {str(r.get("walk",False)).lower()}, {str(r.get("loop",False)).lower()}}}' for i,r in enumerate(layout["roads"])))
    skyline = {lot: mesh for mesh, (lot, _, _) in towers(layout).items()}
    skyline.update({lot[0]: mesh for mesh, lot in bay_buildings(layout).items()})
    def building(b):
        shell = ', TEXT(' + json.dumps(skyline[b[0]]) + ')' if b[0] in skyline else ''
        return '{TEXT('+json.dumps(b[0])+'), '+row(b[1:3])+', '+row(b[3:5])+f', {b[5]}, {b[6]}'+shell+'}'
    array("FBuilding", "Buildings", map(building, layout["buildings"]))
    array("FPlaza", "Plazas", ('{'+row(p[:2])+', '+row(p[2:4])+f', {p[4]}}}' for p in layout["squares"]))
    array("FPlace", "Landmarks", map(named,layout["landmarks"]))
    array("FPlace", "Outposts", map(named,layout["outposts"]))
    array("const TCHAR*", "TerrainTiles", ('TEXT('+json.dumps(t)+')' for t in tiles))
    return "\n".join(out) + "\n"


def main():
    DATA.mkdir(parents=True,exist_ok=True)
    WORK.mkdir(parents=True,exist_ok=True)
    coastal_geometry.OUT = WORK
    layout = json.loads(SOURCE.read_text())
    rim = coastline(layout)
    # Bake roads against the analytic splines; the exported graph is sampled for movement.
    roads = [road_sections(r) for r in layout["roads"]]
    if "--layout-only" in sys.argv:
        field=np.fromfile(DATA/"CoastField.rgba16",dtype="<f2").reshape(WIDTH,WIDTH,4)
        tiles=json.loads((WORK/"terrain.json").read_text())
    else:
        field, distance, hard = fields(layout,rim,roads)
        draw = offshore_margin(field,distance,layout["origin"])
        field.tofile(DATA/"CoastField.rgba16")
        tiles = terrain(field,distance,hard,draw)
        (WORK/"terrain.json").write_text(json.dumps(tiles))
    (DESKTOP/"Source/SailingSimulatorDesktop/MegaIslandLayout.inl").write_text(header(layout,rim,field,roads,tiles))
    print(f"Meridian Island: {len(tiles)} terrain tiles and {WIDTH}² coastal field",flush=True)


if __name__ == "__main__":
    main()
