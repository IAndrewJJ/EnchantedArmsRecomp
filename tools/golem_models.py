"""Local BLUS30028 character conversion to Xbox BND3/XPR2."""
from array import array
from functools import lru_cache
import struct
import zlib
from ps3_tables import check, entries, u32, inspect_character


def align(n, step):
    return (n + step - 1) // step * step


@lru_cache(maxsize=96)
def addresses(width, height, pitch, log, dx, dy):
    # Xenos 2D tile layout, matching ReX texture_util::GetTiledOffset2D.
    offsets = []
    for y in range(dy, dy+height):
        for x in range(dx, dx+width):
            macro = ((x >> 5) + (y >> 5) * (pitch >> 5)) << (log + 7)
            micro = ((x & 7) + ((y & 14) << 2)) << log
            t = macro + ((micro & ~15) << 1) + (micro & 15) + ((y & 1) << 4)
            offsets.append(((t & ~511) << 3) + ((y & 16) << 7) + ((t & 448) << 2)
                           + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (t & 63))
    check(len(set(offsets)) == width*height, "Aliased texture blocks")
    return offsets


def texture(t, body):
    check(t[:4] == b"TPF\0" and u32(t, 8) == 1 and t[24] in (0, 5), "Unknown TPF")
    w, h = struct.unpack_from(">HH", t, 28)
    check(all(16 <= n <= 1024 and not n & (n-1) for n in (w,h)), "Bad dimensions")
    faces = 6 if t[25] else 1
    log = 4 if t[24] else 3
    size = 1 << log
    data = t[u32(t,16):u32(t,16)+u32(t,20)]
    levels = 1 if t[26] == 1 else max(w,h).bit_length()
    first_tail = max(0, min(w,h).bit_length()-5)
    face_bytes = sum(max(1,w >> (m+2))*max(1,h >> (m+2))*size for m in range(levels))
    stride = align(face_bytes, 128) if faces == 6 else face_bytes
    check(len(data) == stride*(faces-1)+face_bytes, "Unexpected mip chain")
    src = array("H", data)
    src.byteswap()
    src = src.tobytes()
    base = len(body)
    mip = 0
    cur = 0
    occupied = set()
    for level in range(levels):
        width, height = max(1,w >> (level+2)), max(1,h >> (level+2))
        if level <= first_tail:
            pitch = align(width, 32)
            layer = pitch * align(height,32) * size
            start = len(body)
            if level == 1:
                mip = start
            body.extend(bytes(layer*faces))
            occupied.clear()
        dx = dy = 0
        if levels > 1 and level >= first_tail:
            k = level-first_tail
            distance = (16 >> k) if k < 3 else (max(w,h) >> (first_tail+k-2))
            if (w <= h) == (k < 3):
                dx = distance // 4
            else:
                dy = distance // 4
        offsets = addresses(width,height,pitch,log,dx,dy)
        check(max(offsets)+size <= layer and occupied.isdisjoint(offsets), "Invalid mip layout")
        occupied.update(offsets)
        for face in range(faces):
            pos = face*stride+cur
            dst = start+face*layer
            for off in offsets:
                body[dst+off:dst+off+size] = src[pos:pos+size]
                pos += size
        cur += width*height*size
    check(cur == face_bytes and len(body) < 1<<28, "Texture range error")
    return struct.pack(">10I",0x30001,0,0xffff0000,0xffff0000,
                       0x80000002 | (align(w,128)//32 << 22), base | (0x54 if log==4 else 0x52),
                       (w-1) | ((h-1)<<13) | ((faces-1)<<26),0xd10,(levels-1)<<6,
                       mip | (0xe00 if faces==6 else 0xa00))


def xpr2(tbnd):
    check(tbnd[:4] == b"BND3" and tbnd[12] == 145, "Invalid texture binder")
    n = u32(tbnd,16)
    check(0 < n <= 64, "Invalid texture count")
    names, records, body = bytearray(), bytearray(), bytearray()
    items = []
    for i in range(n):
        length, at = struct.unpack_from(">II",tbnd,36+i*16)
        t = tbnd[at:at+length]
        name = t[48:t.index(0,48,128)]
        check(name and name not in [v[0] for v in items], "Duplicate texture")
        items.append((name,t))
    index = bytearray(struct.pack(">I",n))
    first = 4+n*16
    record_at = align(first+sum(len(name)+1 for name,_ in items),4)
    for name,t in items:
        index.extend(struct.pack(">4sIII",b"TXCM" if t[25] else b"TX2D",
                                 record_at+len(records),40,first+len(names)))
        names.extend(name+b"\0")
        records.extend(texture(t,body))
    header = (index+names).ljust(record_at,b"\0")+records
    header = header.ljust(align(len(header)+12,4096)-12,b"\0")
    return struct.pack(">4sII",b"XPR2",len(header),len(body))+header+body


def convert_model(blob, key):
    inspect_character(blob,key)
    raw = zlib.decompress(blob[2048:])
    items = entries(raw)
    check(len(items)==6, "Unexpected character members")
    result = bytearray(raw[:152])
    names = []
    for i,(suffix,tag) in enumerate(zip(("tbnd","mdl","smd","m2a","cma","anc"),(0,1,6,11,16,17))):
        name = f"c{key}.{suffix}"
        at,_,data = items[name]
        check(at == 32+i*20, "Unexpected character layout")
        if not i:
            data = xpr2(data)
            name = f"c{key}.xpr"
        struct.pack_into(">II",result,at+12,tag,len(result))
        result.extend(name.encode("ascii")+b"\0")
        names.append((name,at,data))
    for name,at,data in names:
        result.extend(bytes(-len(result)%2048))
        struct.pack_into(">II",result,at+4,len(data),len(result))
        result.extend(data)
    decoded = entries(result)
    for name,at,data in names:
        check(decoded[name][2]==data and decoded[name][1]%2048==0,"Character verification failed")
    compressed = zlib.compress(result, 6)
    archive = bytearray(blob[:2048])
    struct.pack_into(">I",archive,36,len(compressed))
    struct.pack_into(">I",archive,52,len(result))
    return archive+compressed
