"""Local festival arena lightmap repair for the original 360 map."""
from pathlib import Path
import hashlib
import struct
import zlib
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

from ps3_tables import entries, check, u32

MAP = "map/m01_01_00/m01_01_00obj.bnd"
ORIGINAL = "eec7fbf1c2599e977141cacc7f236f0719176e87a6347f38ffa3894d4da901cb"


def face_vertices(model):
    # MDL4, ninth zero-based material, skin and face of spectator A.
    check(model[0x4ce0:0x4ceb] == b"o5016_A_00\0" and
          model[0x4d60:0x4d6d] == b"MdlDmyLitMap\0", "Unexpected face material")
    mesh = 0x7ee0 + 9 * 80
    length, relative = struct.unpack_from(">II", model, mesh+72)
    start = u32(model, 8) + relative
    check(length % 64 == 0 and start + length <= len(model), "Invalid vertex range")
    return range(start, start+length, 64)


def patch(data):
    check(hashlib.sha256(data).hexdigest() == ORIGINAL, "Unexpected arena version")
    start = u32(data, 64)
    raw = bytearray(zlib.decompress(data[start:]))
    models = entries(bytes(raw))
    # Both other instances use UV0 for the dummy lightmap. No new texture
    # data is needed. Leave normals, skinning, UV0 and other channels alone.
    for key in ("o5015.mdl", "o5016.mdl"):
        other = models[key][2]
        check(all(other[v+28:v+36] == other[v+36:v+44] for v in face_vertices(other)),
              "Reference lightmap changed")
    _, base, model = models["o5014.mdl"]
    vertices = face_vertices(model)
    check(len(vertices) == 741 and len(raw) == u32(data, 76), "Unexpected arena layout")
    for v in vertices:
        at = base + v
        raw[at+36:at+44] = raw[at+28:at+36]
    packed = zlib.compress(raw, 6)
    result = bytearray(data[:start])
    struct.pack_into(">I", result, 60, len(packed))
    return result + packed


if __name__ == "__main__":
    local = Path(__file__).resolve().parents[1]/".local"
    result = patch((local/"game"/MAP).read_bytes())
    with (local/"arena-faces-v1.bnd").open("xb") as output:
        output.write(result)
    print(hashlib.sha256(result).hexdigest())
