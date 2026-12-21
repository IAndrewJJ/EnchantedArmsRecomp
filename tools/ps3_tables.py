"""Parameter and name table mergers for the two verified EA disc revisions."""
import struct
import zlib


def check(ok, message):
    if not ok:
        raise ValueError(message)


def u32(data, offset):
    return struct.unpack_from(">I", data, offset)[0]


def entries(data):
    check(data[:4] == b"BND3" and data[12] in (160, 224), "Unsupported binder")
    step = 16 if data[12] == 160 else 20
    count = u32(data, 16)
    check(0 < count < 256, "Invalid binder count")
    result = {}
    end = 32 + step * count
    for i in range(count):
        at = 32 + step * i
        length, start = struct.unpack_from(">II", data, at + 4)
        name_at = u32(data, at + step - 4)
        check(end <= start <= start + length <= len(data) and name_at < start, "Invalid binder extent")
        end = start + length
        name = data[name_at:data.index(0, name_at, start)].decode("ascii").lower()
        check(name and name not in result, "Ambiguous binder name")
        result[name] = (at, start, data[start:end])
    return result


def rebuild(data, changes):
    files = entries(data)
    check(changes.keys() <= files.keys(), "Unknown binder entry")
    out = bytearray(data[:next(iter(files.values()))[1]])
    for name, (at, _, old) in files.items():
        payload = changes.get(name, old)
        out.extend(bytes(-len(out) % 16))
        struct.pack_into(">II", out, at+4, len(payload), len(out))
        out.extend(payload)
    decoded = entries(out)
    check(all(decoded[n][2] == changes.get(n, v[2]) for n, v in files.items()), "Binder verification failed")
    return out


def rows(data, width):
    count = int.from_bytes(data[10:12], "big")
    start = 48 + count * 8
    # The first field excludes the index, even though the data follows it.
    check(count and u32(data, 0) == 48 + width * count and
          int.from_bytes(data[4:6], "big") == start and len(data) == start + width * count,
          "Unexpected parameter layout")
    result = {}
    for i in range(count):
        key, offset = struct.unpack_from(">II", data, 48 + i * 8)
        check(offset == start + i * width and key not in result, "Invalid parameter index")
        result[key] = data[offset:offset+width]
    return result


def combine(base, donor, allowed):
    # Keep Xbox order (including sentinel entries) and interleave only new IDs.
    check([key for key in donor if key in base] == list(base), "Conflicting base order")
    check(not allowed.intersection(base) and allowed <= donor.keys(), "ID conflict")
    return {k: base[k] if k in base else donor[k] for k in donor if k in base or k in allowed}


def merge_rows(base, donor, width, allowed):
    check(base[6:10] == donor[6:10] and base[12:48] == donor[12:48], "Parameter types differ")
    merged = combine(rows(base, width), rows(donor, width), allowed)
    n = len(merged)
    out = bytearray(base[:48])
    struct.pack_into(">IH", out, 0, 48+n*width, 48+n*8)
    struct.pack_into(">H", out, 10, n)
    for i, key in enumerate(merged):
        out.extend(struct.pack(">II", key, 48+n*8+i*width))
    out.extend(b"".join(merged.values()))
    check(rows(out, width) == merged, "Parameter verification failed")
    return out


def strings(data, stride):
    count = u32(data, 0)
    start = 16 + count * stride
    check(0 < count <= 4096 and start < len(data), "Invalid string table")
    table = {}
    for i in range(16, start, stride):
        key = u32(data, i)
        check(key not in table, "Duplicate string ID")
        texts = []
        for j in range(i+4, i+stride, 4):
            pos = u32(data, j)
            end = u32(data, j+8 if j == i+stride-4 else j+4) if j+4 < start else len(data)
            check(start <= pos < end <= len(data) and not (pos | end) & 1 and
                  data[end-2:end] == b"\0\0", "Invalid UTF-16 field")
            texts.append(data[pos:end])
        table[key] = texts
    return table


def merge_strings(base, donor, stride, allowed):
    merged = combine(strings(base, stride), strings(donor, stride), allowed)
    index = bytearray(struct.pack(">I", len(merged)) + base[4:16])
    out = bytearray()
    for key, fields in merged.items():
        index.extend(struct.pack(">I", key))
        for field in fields:
            index.extend(struct.pack(">I", 16 + len(merged)*stride + len(out)))
            out.extend(field)
    result = index + out
    check(strings(result, stride) == merged, "String verification failed")
    return result


def inspect_character(blob, key):
    check(blob[:4] == b"BND3" and blob[12] == 228 and u32(blob, 16) == 1 and
          u32(blob, 40) == 2048 and u32(blob, 36) == len(blob)-2048, "Invalid character archive")
    length = u32(blob, 52)
    check(0 < length <= 32*1024*1024, "Unexpected character size")
    decoder = zlib.decompressobj()
    raw = decoder.decompress(blob[2048:], length+1)
    check(len(raw) == length and decoder.eof and not decoder.unused_data, "Incomplete character")
    items = entries(raw)
    for suffix, magic in (("mdl", b"MDL4"), ("smd", b"SMD4"), ("m2a", b"M2Af"), ("tbnd", b"BND3")):
        check(items[f"c{key}.{suffix}"][2][:4] == magic, "Unknown character format")
    return {name.split(".")[-1]: len(v[2]) for name, v in items.items()}


def merge_tables(xbox, ps3, folder):
    """Quarantined candidate files only. These need texture and save compatibility work."""
    init, battle = "param/initparam.bnd", "battle/battleinitparam.bnd"
    pairs = {}
    for path in (init, battle):
        src, donor = xbox(path), ps3(path.replace("param/", "param/en/"))
        check(rebuild(src, {}) == src, "Xbox binder round trip failed")
        pairs[path] = (src, entries(src), entries(donor))
    ids = set(range(7200, 7500, 10))
    _, x, p = pairs[init]
    for name, size in (("creategolemparam.bin", 528), ("golemrecipeparam.bin", 32), ("itemparam.bin", 96)):
        check(rows(p[name][2], size).keys() - rows(x[name][2], size).keys() == ids,
              "Recipe, item and golem IDs must agree")
    _, bx, bp = pairs[battle]
    skills = rows(bp["skillparam3.bin"][2], 80).keys() - rows(bx["skillparam3.bin"][2], 80).keys()
    names = strings(p["namelist.txt"][2], 8)
    roster = {i: names[i][0].decode("utf-16be").rstrip("\0") for i in sorted(ids)}
    sizes = {"creategolemparam.bin":528, "golemrecipeparam.bin":32, "itemparam.bin":96,
             "unitparam.bin":208, "unitbattleparam.bin":48, "unitvoiceparam.bin":16,
             "skillparam3.bin":80, "skillanimparam.bin":16, "skilleventparam.bin":16}
    text = {"namelist.txt":8, "itemlist2.txt":16, "skilllist.txt":12}
    counts = {}
    for path, (src, base, donor) in pairs.items():
        changes = {}
        for name in base:
            a = base[name][2]
            if name in sizes:
                b, width = donor[name][2], sizes[name]
                extra = rows(b, width).keys() - rows(a, width).keys()
                if name.startswith("unit"):
                    extra = {i for i in extra if 7200 <= i < 7500}
                    check(ids <= extra, "Missing golem battle data")
                changes[name] = merge_rows(a, b, width, extra)
            elif name in text:
                extra = skills if name == "skilllist.txt" else ids
                changes[name] = merge_strings(a, donor[name][2], text[name], extra)
            else:
                continue
            counts[name] = len(extra)
            parent = "text" if name in text else path.split("/")[0]
            loose = folder / parent / name
            loose.parent.mkdir(parents=True, exist_ok=True)
            loose.write_bytes(changes[name])
        (folder / path).write_bytes(rebuild(src, changes))
    return roster, counts
