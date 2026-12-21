"""Compact padded Xenos character variant mip levels for ReX's stacked 2D loader."""
import hashlib
import json
from pathlib import Path
import struct
import sys
import tempfile
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ps3_tables import check, entries, u32

NPCS = (220,230,240,610,611,620,621,800,801,810,811,820,851,1200,1201,
        1210,1211,1450,1470,1620,1621,1630,1631)
PAGE = 16384  # 32 x 32 tiled DXT5 blocks


def compact(texture):
    check(texture[:4] == b"XPR2", "Expected XPR2")
    body = u32(texture,4)+12
    check(body+u32(texture,8)==len(texture), "Invalid texture extent")
    records = [12+u32(texture,20+16*i) for i in range(u32(texture,12))]
    starts = {body+(u32(texture,j+20)&~4095) for j in records} | {len(texture)}
    result = bytearray(texture)
    count = 0
    for j in records:
        fmt, size, _, lod, mip = struct.unpack_from(">5I",texture,j+20)
        if fmt & 4095 != 0x454 or mip & 4095 != 0xa00:
            continue
        w,h,layers = (size&8191)+1,((size>>13)&8191)+1,(size>>26)+1
        check(layers in (2,3) and w in (64,128,256) and h in (64,128,256),
              "Unrecognized NPC texture layout")
        # Mips smaller than 16 texels share the final packed page.
        groups = min(w,h).bit_length()-5
        at = body+(mip&~4095)
        end = at+groups*4*PAGE
        check(end<=min(s for s in starts if s>at), "Mip pages overlap another texture")
        for level in range(groups):
            src = at+level*4*PAGE
            dst = at+level*layers*PAGE
            length = layers*PAGE
            check(not any(texture[src+length:src+4*PAGE]), "Expected empty padding")
            check(all(any(texture[o:o+PAGE]) for o in range(src,src+length,PAGE)), "Empty variant")
            result[dst:dst+length] = texture[src:src+length]
        count += 1
    check(len(result)==len(texture), "Texture size changed")
    return bytes(result), count


def patch(blob, key):
    check(blob[:4]==b"BND3" and u32(blob,16)==1 and u32(blob,40)==2048 and
          u32(blob,36)+2048==len(blob), "Unexpected character binder")
    raw = zlib.decompress(blob[2048:])
    check(len(raw)==u32(blob,52),"Character size mismatch")
    name = f"c{key:04}.xpr"
    _,at,texture=entries(raw)[name]
    updated,count=compact(texture)
    check(count and updated!=texture, "No padded variant textures found")
    packed=zlib.compress(raw[:at]+updated+raw[at+len(texture):],6)
    out=bytearray(blob[:2048])
    struct.pack_into(">I",out,36,len(packed))
    return out+packed,count


def build(root):
    local=root/".local"
    report={}
    with tempfile.TemporaryDirectory(dir=local) as tmp:
        stage=Path(tmp)/"npc-mips-v1"
        stage.mkdir()
        for key in NPCS:
            name=f"c{key:04}comp.bnd"
            original=(local/"game/chr"/name).read_bytes()
            data,count=patch(original,key)
            (stage/name).write_bytes(data)
            report[name]=[hashlib.sha256(original).hexdigest(),hashlib.sha256(data).hexdigest(),count]
        (stage/"report.json").write_text(json.dumps(report,sort_keys=True))
        stage.rename(local/stage.name)
    print(len(report), "models,",sum(r[2] for r in report.values()),"stacked textures")


if __name__=="__main__":
    build(Path(__file__).resolve().parents[1])
