"""Append missing effect names while preserving original Xbox indices."""
import struct
from golem_models import align, texture
from ps3_tables import check, u32
from ps3_content import verified

MODEL = "sfx/model/sfx_mdl.bnd"
TEX = "sfx/model/sfx_tex.xpr"
INDEX = "sfx/bin/sfx_bin.bhd"
DATA = "sfx/bin/sfx_bin.bdt"
DIGESTS = {
    MODEL: ("ba962866a15289d83a82a227b447ccfa77027c68555efac5ae0aa08402998c15",
            "86c7bb05128cf02491a03b0cbde7683f2aae771665987531e08f0927ca948693"),
    TEX: ("ca64da747961fa8a4bbf27c984c862f074f82dc971554b85b8c36b0ca336a810",
          "f73b8b830c81687925ea7b0ed6896cb4eb29ea9be0e6356909d7eeeabc6dda91"),
    INDEX: ("b6003e7e2fe3a60b31abf064080a5ab3f69cca83c59551a3107262948617fab5",
            "9d95f538e015144796a4a914fcaab475aff93757dc4fc1b3d9f0a47b6bd3d877"),
    DATA: ("b5efb0ec70bc2dc7ac09ac24026d171be750115a743f2b7a5df2e1d9e35a85a6",
           "4fa222f026f74e2c8baa9d1a79cd33f4df58d781873e87a0456eff6033376621")
}


def unpack(header, data):
    result = {}
    for i in range(u32(header, 16)):
        kind, length, pos, key, at = struct.unpack_from(">5I", header, 32+20*i)
        name = bytes(header[at:header.index(0, at)])
        check(kind == 0x40000000 and key == i and name not in result and
              pos % 16 == 0 and pos+length <= len(data), "Invalid effect entry")
        result[name] = data[pos:pos+length]
    return result


def merge(x, p, name, count):
    split = name == INDEX
    payload = DATA if split else name
    original = unpack(x[name], x[payload])
    donor = unpack(p[name], p[payload])
    items = {**original, **{k:v for k,v in donor.items() if k not in original}}
    check(len(items) == len(original)+count, "Unexpected effect count")
    header = bytearray(x[name][:32]) + bytes(20*len(items))
    struct.pack_into(">I", header, 16, len(items))
    names = []
    for key in items:
        names.append(len(header))
        header.extend(key+b"\0")
    data = bytearray(x[DATA][:16]) if split else header
    for i, value in enumerate(items.values()):
        data.extend(bytes(-len(data)%16))
        struct.pack_into(">5I", header, 32+20*i, 0x40000000, len(value), len(data), i, names[i])
        data.extend(value)
    check(list(unpack(header, data).items()) == list(items.items()), "Effect round trip failed")
    return {name:header, payload:data}


def textures(base, donor):
    n = u32(base, 12)
    start = 12+u32(base, 4)
    body = bytearray(base[start:])
    records = {}
    for i in range(n):
        kind, pos, size, offset = struct.unpack_from(">4sIII", base, 16+16*i)
        name = base[12+offset:base.index(0, 12+offset)]
        check(size == 40 and name not in records, "Bad effect texture")
        records[name] = (kind, base[12+pos:12+pos+size])
    for i in range(u32(donor, 16)):
        length, pos = struct.unpack_from(">II", donor, 36+16*i)
        t = donor[pos:pos+length]
        name = t[48:t.index(0, 48)]
        if name not in records:
            check(not t[25], "Unexpected effect cubemap")
            records[name] = (b"TX2D", texture(t, body))
    check(len(records) == n+7, "Unexpected texture count")
    header = bytearray(struct.pack(">I",len(records))) + bytes(16*len(records))
    desc = align(len(header)+sum(len(k)+1 for k in records),4)
    for i,(name,(kind, value)) in enumerate(records.items()):
        struct.pack_into(">4sIII", header, 4+i*16, kind, desc+40*i, 40, len(header))
        header.extend(name+b"\0")
    header.extend(bytes(desc-len(header)))
    header.extend(b"".join(v for _,v in records.values()))
    header.extend(bytes(-(len(header)+12)%4096))
    return struct.pack(">4sII", b"XPR2", len(header), len(body))+header+body


def effects(original, stream, directory):
    x, p = {}, {}
    for name, (xhash, phash) in DIGESTS.items():
        x[name] = verified(original(name), xhash, name)
        offset, size = directory[name.replace(".xpr", ".tbnd")]
        check(size < 11000000, "Oversized effects")
        stream.seek(offset)
        p[name] = verified(stream.read(size), phash, name)
    return {**merge(x,p,MODEL,4), **merge(x,p,INDEX,278), TEX:textures(x[TEX],p[TEX])}
