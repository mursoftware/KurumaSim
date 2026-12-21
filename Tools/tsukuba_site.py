"""TC2000 ground and track-visible tree lines in the 2471 x 1710 aerial."""
import numpy as np
import shapely as sh
from shapely import LineString, Polygon

# Keep the same signed short scale as the original mesh, including its +36 m
# grid offset. Extending the map would also quantize the kerbs differently.
LIMIT = 476.
STEP = LIMIT / 32767
EXTENT = (-364, -354, 440, 474)

# Distant silhouettes on the outside of TC2000. Coordinates use the same
# aerial pixels as the near trees. Heights are measured to the top of
# each card. The cutout varies the actual crowns. Leave the infield open.
# (atlas row, horizontal repeat in metres, [(u, v, height), ...])
TREE_LINES = [
    # West side. The small wood beside T1 is seen again through the fence
    # on the way out of the final bend (R35 2:39 and 3:27–3:30).
    (1, 104, [(625,608,5),(671,645,17),(702,689,19),(689,744,13),(664,767,4)]),
    (0, 121, [(754,576,8),(678,623,13),(598,686,19),(541,681,16),
              (515,734,18),(498,852,15),(470,942,16),
              (428,1021,10),(454,1140,18)]),
    (3, 78, [(566,1139,6),(618,1164,11),(668,1177,8),(695,1170,4)]),
    (0, 112, [(636,1186,6),(578,1197,15),(498,1272,18),(479,1348,13),
              (433,1390,17),(381,1504,11)]),
    # South-west grove behind the open seats. A lower, more distant strip
    # continues beyond the workshop roofs in the approach to the final bend.
    (0, 128, [(653,1342,7),(660,1403,16),(667,1468,18),(685,1531,16),
              (746,1590,15),(799,1572,14),(914,1667,18),(1013,1686,12),(1115,1670,19),
              (1227,1653,15),(1286,1575,17),(1323,1473,13)]),
    (2, 82, [(898,1464,9),(929,1476,15),(952,1472,12),(973,1481,5)]),
    # Back straight. Keep the winter branches in front of a dark, lower
    # understorey. The far edge rises behind the first hairpin signs.
    (2, 93, [(1357,1276,8),(1259,1196,12),(1213,1209,13),(1168,1280,13),
             (1127,1323,11),(1110,1337,2)]),
    (1, 130, [(1110,1337,2),(1144,1359,17),(1250,1443,18),(1313,1494,21),
              (1384,1449,15),(1452,1353,11)]),
    # The east boundary seen through the 80R mesh and over the guardrail
    # leaving the second hairpin. Keep the skyline below the power lines.
    (3, 117, [(1452,1353,11),(1491,1384,15),(1552,1349,11),(1593,1246,13),
              (1619,1178,14),(1639,1074,13),(1659,978,16),(1674,893,12),
              (1691,795,16),(1686,741,10)]),
    (0, 95, [(1704,804,6),(1709,745,12),(1671,703,8),(1604,646,6),
             (1591,617,10),(1553,577,7)]),
    # North of the Dunlop arch. Dip below the barriers at the hairpin,
    # so the isolated group of evergreens remains the dominant landmark.
    (3, 120, [(1504,552,8),(1418,508,6),(1356,464,11),(1260,424,14),(1201,409,8)]),
]


def circuit_outline(edges, link):
    outer, inner = [Polygon(edge[:, [0, 2]]) for edge in edges]
    road = outer.difference(inner)
    return sh.union_all([road, *sh.polygons(link[:, :, [0, 2]])], grid_size=.00001)




class Site:
    def __init__(self, aerial, edges, link, offset):
        self.origin = aerial(0, 0)[[0, 2]]
        self.axes = np.array([aerial(1, 0), aerial(0, 1)])[:, [0, 2]] - self.origin
        self.inverse = np.linalg.inv(self.axes)
        self.offset = offset[[0, 2]]
        self.footprint = circuit_outline(edges, link)
        self.samples = np.vstack([*edges, link.reshape(-1, 3)])
        self.index = sh.STRtree(sh.points(self.samples[:, [0, 2]]))
        self.bounds = sh.box(*EXTENT)

    def xz(self, uv):
        return np.asarray(uv) @ self.axes + self.origin

    def pixels(self, xz):
        return (np.asarray(xz) - self.origin) @ self.inverse

    def elevation(self, xz):
        """Approximate outside grades, blending to the actual banked perimeter."""
        uv = self.pixels(xz)
        u, v = uv.T
        # The paddock lies on the T1 rise. The back straight is nearly level.
        h = -.55 + 3.35*np.exp(-((u-920)/255)**2 - ((v-616)/267)**2)
        h += .93*np.exp(-((u-1430)/279)**2 - ((v-596)/341)**2)
        h -= .38*np.exp(-((u-1012)/106)**2 - ((v-1110)/121)**2)
        pts = sh.points(xz)
        # Inverse-distance interpolation across narrow infield strips. Include
        # both sides of the strip and pin the last few cm to the wall toe.
        i, j = self.index.query(pts, predicate='dwithin', distance=32.)
        dist2 = np.sum((xz[i]-self.samples[j][:, [0, 2]])**2, axis=1)
        w = np.maximum(0, 1-dist2/1024)**2 / (.05+dist2)**1.5
        weight = np.bincount(i, weights=w, minlength=len(h))
        values = np.bincount(i, weights=w*(self.samples[j, 1]-.045), minlength=len(h))
        h = (.007*h + values)/(.007+weight)
        # Estimated rises along the back straight and the outside of the final
        # bend. Fade them out near the wall so the toe still follows the bank.
        for line, rise, spread in [
                ([(1198,1178),(1152,1238),(1103,1303)], .78, 11),
                ([(768,1193),(785,1294),(839,1361)], .55, 15)]:
            r = sh.distance(sh.points(uv), LineString(line))
            h += rise*np.exp(-(r/spread)**2) * (.025/(.025+weight))
        return h

    def ground(self, quad):
        # One continuous grass base. Only resolve grades near the circuit.
        # The outer apron needs no detail, but its extent sets the OBJ scale.
        def pack(xz):
            return np.trunc((xz-self.offset).round(5).astype('f') / LIMIT * 32767).astype(float)

        boundary = sh.transform(self.bounds, pack)
        road = sh.make_valid(sh.transform(self.footprint, pack))
        verge = road.buffer(round(26/STEP)).simplify(round(2/STEP))
        x0, z0, x1, z1 = verge.bounds
        stride = round(12/STEP)
        grid = [LineString([(x,z0),(x,z1)]) for x in np.arange(x0+stride,x1,stride)]
        grid += [LineString([(x0,z),(x1,z)]) for z in np.arange(z0+stride,z1,stride)]
        lines = [boundary.boundary, road.boundary, verge.boundary, *sh.intersection(grid,verge)]
        network = sh.union_all(lines, grid_size=1)
        # Snap grid cuts onto existing packed wall vertices. A new point
        # partway along a sloping wall segment would round independently.
        nodes = sh.get_coordinates(network)
        wall = road.boundary
        sh.prepare(wall)
        on_wall = sh.dwithin(wall, sh.points(nodes), .75)
        vertices = sh.get_coordinates(wall)
        nearest = sh.STRtree(sh.points(vertices)).nearest(sh.points(nodes[on_wall]))
        nodes[on_wall] = vertices[nearest]
        network = sh.union_all(sh.get_parts(sh.set_coordinates(network,nodes)), grid_size=1)
        cells = sh.get_parts(sh.polygonize(sh.get_parts(network)))
        centres = sh.point_on_surface(cells)
        cells = cells[~sh.contains(road, centres)]
        triangles = sh.get_parts(sh.constrained_delaunay_triangles(cells))
        ticks = sh.get_coordinates(triangles).reshape(-1,4,2)[:,:3]
        unique, index = np.unique(ticks.reshape(-1,2), axis=0, return_inverse=True)
        # Encode the middle of each truncation interval, except at the limit.
        xz = np.clip(unique+.5*np.sign(unique),-32767,32767)*STEP + self.offset
        assert np.array_equal(pack(xz), unique)
        xyz = np.column_stack([xz[:,0], self.elevation(xz), xz[:,1]])
        faces = xyz[index.reshape(-1,3)]
        up = np.cross(faces[:,1]-faces[:,0],faces[:,2]-faces[:,0])[:,1]
        assert np.all(up != 0)
        faces[up<0] = faces[up<0, ::-1]
        self.surface = faces
        self.surface_index = sh.STRtree(sh.polygons(faces[:,:,[0,2]]))
        for face in faces:
            quad('Grass', face, face[:,[0,2]]/9, 'Ground')
        print('off-course ground', len(faces), 'triangles', round(abs(up).sum()/2), 'm2')

    def ground_levels(self, xz):
        # Sample the actual triangulation. The interpolated verge can differ
        # from the grade function, especially on the back-straight berm.
        faces = self.surface[self.surface_index.nearest(sh.points(xz))]
        a,b,c = faces.transpose(1,0,2)
        n = np.cross(b-a,c-a)
        delta = np.sum((xz-a[:,[0,2]])*n[:,[0,2]], axis=1)
        return a[:,1]-delta/n[:,1]

    def tree_lines(self, roofs):
        """Ground the long cards at each bend and carry U across the joins."""
        protected = sh.union_all([self.footprint, *roofs])
        for row, repeat, knots in TREE_LINES:
            uvh = np.array(knots)
            xz = self.xz(uvh[:,:2])
            line = LineString(xz)
            assert self.bounds.contains(line) and line.disjoint(protected), knots
            distances = np.linalg.norm(np.diff(xz,axis=0),axis=1)
            u = np.r_[0, np.cumsum(distances)]/repeat
            ground = self.ground_levels(xz)
            base = np.column_stack((xz[:,0],ground-.8,xz[:,1]))
            top = base.copy()
            top[:,1] = ground+uvh[:,2]
            # Each 256 px strip in TreeBelt has a clear margin above the
            # crowns (y=16) and a solid band below the trunks (y=235).
            v0,v1 = 1-(row*256+np.array([235,16]))/1024
            for i,(u0,u1) in enumerate(zip(u,u[1:])):
                yield ([base[i],base[i+1],top[i+1],top[i]],
                       [(u0,v0),(u1,v0),(u1,v1),(u0,v1)])

    def trees(self, roofs):
        """Trace only the silhouettes visible over the barriers from the car."""
        # Trunk lines in photo pixels, height in metres, deciduous fraction.
        # The close winter wood has two staggered layers. End it before the
        # 50 m board to leave the green hall in view (R35 3:19–3:22).
        belts = [
            ([(1264,1105),(1240,1136),(1222,1164),(1186,1210),(1135,1275)], 14.8, 1.),
            ([(1277,1116),(1244,1161),(1210,1207),(1178,1266),(1152,1288)], 15.5, 1.),
            # Only a compact evergreen crown projects above the second hairpin.
            ([(1434,548),(1462,565),(1498,576)], 13.8, 0.),
            # The low skyline across the 80R. Keep it below the wall at exit.
            ([(1623,684),(1666,706)], 6.8, .24),
            ([(714,675),(724,690),(717,746)], 13.4, .23),
            # Visible sections behind the final stand, shed and home straight.
            ([(850,1530),(819,1520),(788,1544)], 18.2, .83),
            ([(516,1318),(523,1256),(602,1236)], 15.4, .28),
            ([(525,1156),(595,1181),(648,1191)], 14.8, .35),
            ([(670,1186),(705,1212)], 9.1, .7),
            # The same short skyline is visible through the open right at
            # 80R and above the guardrail at the hairpin exit (3:04, 3:14).
            ([(1629,1092),(1616,1168)], 11.6, .08),
            # Bare crowns across the first hairpin from the MATSUNAGA sign,
            # and just outside the end of the covered stand (2:54 and 3:24).
            ([(1147,1283),(1123,1304),(1115,1320),(1116,1336)], 15.8, 1.),
            ([(946,1462),(921,1459),(905,1463)], 12., 1.),
            # Short clump between the yellow panels and the rising roof
            # on the Dunlop approach. Keep the rest of this skyline open.
            ([(1017,943),(1033,933)], 9.4, 0.),
        ]
        protected = sh.union_all([self.footprint, *roofs])
        sh.prepare(protected)
        trees = []
        for index,(uv, mean, deciduous) in enumerate(belts):
            rng = np.random.default_rng(241+index)
            line = LineString(self.xz(uv))
            spacing = .26 if deciduous==1 else .4
            count = max(1, round(line.length / (mean*spacing)))
            t = (np.arange(count)+rng.uniform(.18,.82,count))/count
            xz = sh.get_coordinates(sh.line_interpolate_point(line, t, normalized=True))
            xz += rng.uniform(-1.25,1.25,xz.shape)
            heights = mean*rng.uniform(.81,1.13,count)
            points = sh.points(xz)
            clearance = .46*heights+.6
            free = ~sh.dwithin(protected,points,clearance)
            free &= sh.contains(self.bounds,points)
            free &= ~sh.dwithin(self.bounds.boundary,points,clearance)
            for point, h in zip(xz[free], heights[free]):
                trees.append((point, h, rng.random()<deciduous))

        levels = self.ground_levels(np.array([p for p,_,_ in trees]))
        for ((x,z),h,bare), level in zip(trees,levels):
            # Leave the transparent margin below the foot underground.
            yield np.array([x,level-h*(.021 if bare else .035),z]), h, bare
