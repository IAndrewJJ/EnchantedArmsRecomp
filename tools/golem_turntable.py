"""Prepare local encyclopedia meshes from the player's character binders."""
import math
import struct
import zlib
from pathlib import Path

from ps3_tables import entries, rows, u32


def transform(values):
    tx, ty, tz, rx, ry, rz, sx, sy, sz = values
    x, y, z = math.cos(rx), math.cos(ry), math.cos(rz)
    a, b, c = math.sin(rx), math.sin(ry), math.sin(rz)
    # Same X, Z, Y rotation order as the MDL4 bind skeleton.
    return ((y*z*sx, (b*a-y*c*x)*sy, (b*x+y*c*a)*sz, tx),
            (c*sx, z*x*sy, -z*a*sz, ty),
            (-b*z*sx, (y*a+b*c*x)*sy, (y*x-b*c*a)*sz, tz))


def compose(parent, local):
    return tuple(tuple(sum(row[k]*local[k][j] for k in range(3)) +
                       (row[3] if j == 3 else 0) for j in range(4)) for row in parent)


def inverse(m):
    (a, b, c, x), (d, e, f, y), (g, h, i, z) = m
    det = a*(e*i-f*h) - b*(d*i-f*g) + c*(d*h-e*g)
    if abs(det) < 1e-12:
        raise ValueError("Singular bone transform")
    rows = ((e*i-f*h, c*h-b*i, b*f-c*e), (f*g-d*i, a*i-c*g, c*d-a*f),
            (d*h-e*g, b*g-a*h, a*e-b*d))
    return tuple((u/det, v/det, w/det, -(u*x+v*y+w*z)/det) for u, v, w in rows)


# Idle clips can leave physics-driven tails stick straight, even below the
# floor. Only pose the reviewed chains. Keep the socket and segment lengths.
TAIL_ARCS = {5150: 2.55, 5530: 3.5, 5670: 4.1, 5920: 3.3, 6290: 2.0,
             7010: 2.25, 7020: 2.4, 7080: 2.5, 7200: 2.3, 7270: 2.1}


def pose_tail(b, bones, pose, model):
    if model not in TAIL_ARCS:
        return
    chain = []
    for i in sorted(pose):
        p = bones + i*144
        name = b[p:p+32].split(b"\0")[0].lower()
        if name.startswith((b"sippo", b"shippo", b"shipo")) or (model == 5920 and name.startswith(b"o_")):
            chain.append(i)
    if len(chain) < 5:
        return
    for a, i in zip(chain, chain[1:]):
        if struct.unpack_from(">H", b, bones+i*144+92)[0] != a:
            return
    points = [move(pose[i], (0, 0, 0)) for i in chain]
    dx, dy, dz = (b-a for a, b in zip(points[0], points[-1]))
    length = sum(map(math.dist, points, points[1:]))
    horizontal = math.hypot(dx, dz)
    if horizontal < .001 or math.hypot(dx, dy, dz) < .98 * length:
        return
    # Rotate in the vertical plane of the tail, then rebuild each socket
    # from the previous joint. No mesh scaling or edits to the battle files.
    u, v = dx/horizontal, dz/horizontal
    lift = max(0., -math.atan2(dy, horizontal) - .13)
    pivot = points[0]
    for k, i in enumerate(chain):
        angle = lift + TAIL_ARCS[model]*k/(len(chain)-1)
        c, s = math.cos(angle), math.sin(angle)
        r = ((1+(c-1)*u*u, -s*u, (c-1)*u*v, 0),
             (s*u, c, s*v, 0),
             ((c-1)*u*v, -s*v, 1+(c-1)*v*v, 0))
        origin = move(r, points[k])
        matrix = tuple(row[:3]+(p-q,) for row, p, q in zip(r, pivot, origin))
        pose[i] = compose(matrix, pose[i])
        if k+1 < len(chain):
            pivot = move(matrix, points[k+1])


def battle_pose(b, bones, anim, model=None):
    # Sample the opening key of the combat idle clip. M2Af uses half-float
    # translations, milliradians and thousandths of scale, with Y inverted.
    n, count, vectors = struct.unpack_from(">3I", anim, 12)
    if anim[:4] != b"M2Af" or count != u32(b, 24) or not 0 < count <= 1024:
        raise ValueError("Mismatched animation skeleton")
    pool = 32 + n*8
    clip = next(u32(anim, p+4) for p in range(32, pool, 8) if u32(anim, p) >> 16 == 2000)
    bind, pose = {}, {}

    def vector(key, field, fmt):
        index = u32(anim, key+field)
        if index >= vectors:
            raise ValueError("Invalid animation vector")
        return struct.unpack_from(fmt, anim, pool+index*6)

    def build(i, depth=0):
        if i in bind:
            return
        if i >= count or depth > 256:
            raise ValueError("Invalid animation hierarchy")
        p = bones + 144*i
        parent = struct.unpack_from(">H", b, p+92)[0]
        rest = transform(struct.unpack_from(">9f", b, p+32))
        key = u32(anim, clip+32*i+8)
        stance = rest
        if key:
            tx, ty, tz = vector(key, 4, ">3e")
            rx, ry, rz = vector(key, 16, ">3h")
            sx, sy, sz = vector(key, 28, ">3h")
            stance = transform((tx, -ty, tz, -rx/1000, ry/1000, -rz/1000,
                                sx/1000, sy/1000, sz/1000))
        if parent != 65535:
            build(parent, depth+1)
            rest = compose(bind[parent], rest)
            stance = compose(pose[parent], stance)
        bind[i], pose[i] = rest, stance

    for i in range(count):
        build(i)
    pose_tail(b, bones, pose, model)
    return pose, {i: compose(pose[i], inverse(bind[i])) for i in bind}


def move(matrix, xyz):
    x, y, z = xyz
    return tuple(a*x+b*y+c*z+d for a, b, c, d in matrix)


def convert(path, key):
    raw = zlib.decompress(path.read_bytes()[2048:])
    files = entries(raw)
    b, t = (files[f"c{key:04}.{ext}"][2] for ext in ("mdl", "xpr"))
    if b[:4] != b"MDL4" or t[:4] != b"XPR2":
        raise ValueError("Unsupported model")
    textures = {}
    for i in range(u32(t, 12)):
        n = 12 + u32(t, 28+16*i)
        fmt, size = struct.unpack_from(">II", t, 32 + u32(t, 20+16*i))
        textures[t[n:t.index(0, n)].lower()] = (fmt & 63, (size & 8191)+1,
                                               ((size >> 13) & 8191)+1, 12+u32(t, 4)+(fmt & ~4095))
    start = 128 + 48*u32(b, 16)
    bones = start + 2112*u32(b, 20)
    meshes = bones + 144*u32(b, 24)
    pose, skin = battle_pose(b, bones, files[f"c{key:04}.m2a"][2], key)
    base = u32(b, 8)
    used = {}
    data = bytearray()
    for m in range(u32(b, 28)):
        j = meshes + 80*m
        mat = start + 2112*b[j+1]
        n = b.index(b"g_DiffuseTexture", mat, mat+2112)+31
        name = b[n:b.index(0, n)].lower()
        tex = used.setdefault(name, len(used))
        palette = struct.unpack_from(">28H", b, j+8)
        stride = (64, 84)[b[j]]
        il, io, vl, vo = struct.unpack_from(">4I", b, j+64)
        if vl % stride or il % 2:
            raise ValueError("Bad mesh extent")
        data.extend(struct.pack("<3I", tex, vl//stride, il//2))
        data.extend(b[base+io:base+io+il])
        for v in range(base+vo, base+vo+vl, stride):
            xyz = struct.unpack_from(">3f", b, v)
            if stride == 64:
                slot = struct.unpack_from(">H", b, v+60)[0]
                xyz = move(pose[palette[slot]], xyz)
            else:
                weights = struct.unpack_from(">4h4f", b, v+60)
                x = y = z = total = 0.
                for slot, weight in zip(weights[:4], weights[4:]):
                    if weight == 0:
                        continue
                    if slot < 0 or slot >= len(palette) or not 0 < weight <= 1.001:
                        raise ValueError("Invalid skin weight")
                    dx, dy, dz = move(skin[palette[slot]], xyz)
                    x += dx*weight
                    y += dy*weight
                    z += dz*weight
                    total += weight
                if not .95 < total < 1.05:
                    raise ValueError("Missing vertex influences")
                xyz = x/total, y/total, z/total
            if not all(math.isfinite(c) for c in xyz):
                raise ValueError("Invalid posed vertex")
            data.extend(struct.pack("<5f", *xyz, *struct.unpack_from(">2f", b, v+28)))
    out = bytearray(struct.pack("<4sII", b"G3D1", len(used), u32(b, 28)))
    for name in used:
        fmt, w, h, offset = textures[name]
        length = ((w+127)//128)*((h+127)//128)*(8192 if fmt == 18 else 16384)
        out.extend(struct.pack("<3I", fmt, w, h))
        out.extend(t[offset:offset+length].ljust(length, b"\0"))
    return out + data


def prepare(local, game, extra=False):
    folder = local / "golem-models-v2"
    folder.mkdir(exist_ok=True)
    if extra:
        models = {k+9: k for k in range(7200, 7500, 10)}
    else:
        units = rows((game/"battle/unitparam.bin").read_bytes(), 208)
        models = {i: int.from_bytes(row[:2], "big") for i, row in units.items()
                  if i == 179 or (5009 <= i <= 7199 and i % 10 == 9 and i != 6939)}
    for i, k in models.items():
        src = game/"chr"/f"c{k:04}comp.bnd"
        dest = folder/f"{i}.bin"
        if (not dest.exists() or src.stat().st_mtime_ns > dest.stat().st_mtime_ns or
                (k in TAIL_ARCS and Path(__file__).stat().st_mtime_ns > dest.stat().st_mtime_ns)):
            tmp = dest.with_suffix(".partial")
            tmp.write_bytes(convert(src, k))
            tmp.replace(dest)
    return len(models)
