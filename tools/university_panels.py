"""Build a separate local atrium map. Never write into a disc or linked game folder."""
from array import array
from pathlib import Path
import hashlib
import struct
import zlib
import sys
sys.path.insert(0, str(Path(__file__).resolve().parent))
from golem_models import addresses
from ps3_tables import check, u32

MAP = "map/m00_08_00/m00_08_00map.bnd"
ORIGINAL = "ee25e3f279ad67a114a270570367cb46aae1d32a8ec83843c0c25c17de4ff0f8"


def build(blob, blocks):
    check(hashlib.sha256(blob).hexdigest() == ORIGINAL, "Unsupported university map")
    start, second = u32(blob, 40), u32(blob, 64)
    tex = bytearray(zlib.decompress(blob[start:second]))
    body = 12 + u32(tex, 4)
    record = 12 + u32(tex, 20)
    check(tex[12+u32(tex, 28):].startswith(b"m00_08_00_000\0") and
          u32(tex, record+20) == 0x52 and len(tex) == body+u32(tex, 8), "Unexpected atlas")
    # Append new pages so all unrelated base and mip pointers remain unchanged.
    base = len(tex)-body
    src = array("H", blocks)
    src.byteswap()
    src = src.tobytes()
    pos = 0
    for level in range(5):
        w, h = 128 >> level, 1024 >> level
        pitch = max(32, w)
        tile = bytearray(pitch*h*8)
        for off in addresses(w, h, pitch, 3, 0, 0):
            tile[off:off+8] = src[pos:pos+8]
            pos += 8
        check(len(tile) == pitch*h*8, "Incomplete artwork")
        tex.extend(tile)
    check(pos <= len(src) and base % 4096 == 0, "Invalid page layout")
    struct.pack_into(">6I", tex, record+16, 0x84000002, base | 0x52,
                     511 | (4095 << 13), 0xd10, 4 << 6, (base+1048576) | 0xa00)
    struct.pack_into(">I", tex, 8, len(tex)-body)
    payload = zlib.compress(tex, 5)
    result = bytearray(blob[:start])+payload
    result.extend(bytes(-len(result) % 2048))
    struct.pack_into(">I", result, 36, len(payload))
    struct.pack_into(">I", result, 52, len(tex))
    struct.pack_into(">I", result, 64, len(result))
    result.extend(blob[second:])
    check(zlib.decompress(result[start:]) == tex and result[u32(result,64):] == blob[second:],
          "Map verification failed")
    return result


if __name__ == "__main__":
    local = Path(__file__).resolve().parents[1]/".local"
    output = local/"atrium-v1.bnd"
    result = build((local/"game"/MAP).read_bytes(), (local/"atrium.dxt").read_bytes())
    with output.open("xb") as dest:
        dest.write(result)
    print(hashlib.sha256(result).hexdigest())
