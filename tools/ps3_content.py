"""Prepare a private dual-disc campaign with additional scenes and golems."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import stat
import struct
import sys
import tempfile
import uuid

sys.path.insert(0, str(Path(__file__).resolve().parent))
from inspect_disc import Disc
from ps3_clips import CLIPS, checksum, convert
from ps3_tables import check, inspect_character, merge_tables
from setup_game import XEX_SHA256

# These Lua 5.0 builds have identical number and instruction formats. Replace
# only the two zero-upvalue leaf prototypes. The Xbox maps, flags and every
# sibling function remain in place. Offsets apply ONLY to the hashes below.
SCENES = {
    "m01_01_00": (
        35254, 36015, 35507, 36288,
        "ab9684e89fa58835b37f0584c7bc881e0ce5205c4ccba04ae7ecac7ed4caed96",
        "75a532ec2d513d788863e8cafcdb31a56a35d2d24d5c8409c89fff4a211fc103",
        "98466656b0a98f1c77674874bab61fd9e01fc22f56bab424b326b851c5c2a249"),
    "m86_03_00": (
        23566, 24126, 25513, 26093,
        "bf55018e6a0b3f0958d3d3408d5812e27957b7655fabd68995f2309fbe0ca6cf",
        "e2a8e2d3a2a0a6b573ceef4e21d75f564d1905c731a5ad3e06b2a0a8a7133867",
        "691af87f7d1a8d91d33f1f67efa096171b71dbc15e5bcb09484795264afac475"),
}
TABLES = {
    "param/initparam.bnd": "b4a1f21e7122d90636b5a0ec7ad0b4804c79d8e046f4a6733291717557fe11f2",
    "param/en/initparam.bnd": "d87635f5184ab9c382ec5da1b84ed35ca5e26efa66088eeebbf6736535657a67",
    "battle/battleinitparam.bnd": "17d0261827b77808a1fba528452be9018be7db53c52e71be8c171631a9e59667",
    "ps3battle": "c67311f8a5de505ffb72e1dcebbaceb69b88d618afd451b2933d2194ca1b9b5f",
}
SUBTITLE = "8e1d77e20b8c8ceb1c5717df631d32cc85c0150a6e025ffe11428b98e255b148"
CHARACTERS = "724cf04977698bd471a579d006b2e69351a6f65a956317ae03ee7e64c3fb5610"
PAYLOAD = {"Event/Lua/" + k + ".out": v[-1] for k, v in SCENES.items()}
PAYLOAD["text/movie06.bin"] = SUBTITLE
MOVIES = {k: "movie/" + k.replace("en/", "").replace("jp/", "JP/") + ".wmv" for k in CLIPS}


def verified(data, expected, label):
    check(hashlib.sha256(data).hexdigest() == expected, "Unsupported or damaged " + label)
    return data


def joliet(stream):
    """Bounded ISO/Joliet directory reader. No disc names are used as output paths."""
    size = os.fstat(stream.fileno()).st_size

    def read(pos, length):
        check(0 <= pos <= pos + length <= size, "Invalid PS3 disc extent")
        stream.seek(pos)
        block = stream.read(length)
        check(len(block) == length, "Incomplete PS3 image")
        return block

    def extent(record):
        block, length = struct.unpack_from("<I4xI", record, 2)
        check((block, length) == struct.unpack_from(">I4xI", record, 6) and
              block * 2048 + length <= size and not record[25] & 128, "Invalid ISO extent")
        return block * 2048, length

    desc = read(17 * 2048, 2048)
    check(desc[:7] == b"\x02CD001\x01" and desc[88:91] in (b"%/@", b"%/C", b"%/E")
          and desc[128:132] == b"\x00\x08\x08\x00", "Choose the readable USA PS3 ISO (BLUS30028)")
    pending = [("", *extent(desc[156:190]))]
    seen, files = set(), {}
    total = 0
    while pending:
        prefix, pos, length = pending.pop()
        total += length
        check(pos not in seen and len(seen) < 1024 and len(prefix) <= 512 and
              total <= 16*1024*1024, "Invalid PS3 directory tree")
        seen.add(pos)
        data = read(pos, length)
        i = 0
        while i < length:
            n = data[i]
            if not n:
                i += 2048 - i % 2048
                continue
            check(n >= 34 and i+n <= length, "Invalid ISO directory record")
            record = data[i:i+n]
            i += n
            if record[32] == 1 and record[33] in (0, 1):
                continue
            check(2 <= record[32] <= n-33 and record[32] % 2 == 0, "Invalid ISO name")
            part = record[33:33+record[32]].decode("utf-16be").lower().removesuffix(";1")
            check(part not in ("", ".", "..") and not any(c in part for c in "/\\:\0"), "Bad ISO path")
            key = prefix + part
            # The three large sound banks span multiple ISO extents. They are
            # outside this importer and cannot be treated as contiguous files.
            if key.startswith("ps3_game/usrdir/sound/"):
                continue
            if record[25] & 2:
                pending.append((key+"/", *extent(record)))
            else:
                check(key not in files and len(files) < 10000, "Conflicting PS3 directory entries")
                files[key] = extent(record)
    sfo = files.get("ps3_game/param.sfo")
    check(sfo and sfo[1] == 976, "Expected the USA PS3 edition of Enchanted Arms")
    verified(read(*sfo), "9aae59c64a6d0bb5af071fdb5a7a87f94eee0fb2c615baa4abc0c02d6d2b6d7c",
             "PS3 edition. Select a readable BLUS30028 disc")
    prefix = "ps3_game/usrdir/"
    return {k[len(prefix):]: v for k, v in files.items() if k.startswith(prefix)}


def splice(key, original, donor):
    a, b, c, d, xhash, phash, result = SCENES[key]
    verified(original, xhash, "Xbox script " + key)
    verified(donor, phash, "PS3 script " + key)
    return verified(original[:a] + donor[c:d] + original[b:], result, "merged event")


def game_root(root):
    local = (root / ".local").resolve()
    check(local.parent == root and local.name == ".local", "Invalid installation path")
    out = local / "ps3-content"
    game = local/"game"
    if game.resolve() != game:
        # Only the developer installation has an explicitly pinned read-only base.
        pin = local/"dual-campaign.txt"
        check(pin.resolve() == pin and pin.is_file() and
              str(game.resolve(strict=True)) == pin.read_text(encoding="utf-8"),
              "Linked game folder")
    check(out.resolve() == out, "Linked content folder")
    return out


def add_campaign(root, stage, ps3_iso, receipt):
    from golem_preview import game_changes
    changes = game_changes((root/".local/game").resolve(strict=True), stage/"offline", ps3_iso)
    receipt["campaign"] = {}
    for name, data in changes.items():
        path = stage/"campaign"/name
        path.parent.mkdir(parents=True, exist_ok=True)
        check(not path.exists(), "Duplicate campaign file")
        path.write_bytes(data)
        receipt["campaign"][name] = hashlib.sha256(data).hexdigest()
    receipt["version"] = 2


def prepare_movie_tools(root):
    import contextlib
    import subprocess
    import zipfile
    from setup_game import download
    from ps3_clips import FFMPEG_SHA

    tools = root / ".local/ps3-tools"
    tools.mkdir(exist_ok=True)
    check(tools.resolve() == tools, "Linked movie tools folder")
    decoder = tools / "ffmpeg.exe"
    if not decoder.is_file() or checksum(decoder) != FFMPEG_SHA:
        package = {
            "name": "imageio_ffmpeg-0.6.0-py3-none-win_amd64.whl",
            "url": "https://files.pythonhosted.org/packages/2c/c6/fa760e12a2483469e2bf5058c5faff664acf66cadb4df2ad6205b016a73d/imageio_ffmpeg-0.6.0-py3-none-win_amd64.whl",
            "bytes": 31246824, "algorithm": "sha256",
            "digest": "02fa47c83703c37df6bfe4896aab339013f62bf02c5ebf2dce6da56af04ffc0a",
        }
        with contextlib.redirect_stdout(sys.stderr):
            archive = download(package, tools)
        with zipfile.ZipFile(archive) as wheel:
            exe, = [n for n in wheel.namelist() if n.startswith("imageio_ffmpeg/binaries/") and n.endswith(".exe")]
            binary = wheel.read(exe)
        check(hashlib.sha256(binary).hexdigest() == FFMPEG_SHA, "Unexpected video tool")
        with tempfile.NamedTemporaryFile(dir=tools, delete=False) as tmp:
            tmp.write(binary)
        Path(tmp.name).replace(decoder)
    shell = Path(os.environ["SystemRoot"]) / "System32/WindowsPowerShell/v1.0/powershell.exe"
    run = subprocess.run([shell, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                          root/"scripts/build-ps3-tools.ps1", "-PreviewRoot", root,
                          "-Ffmpeg", decoder], cwd=root, capture_output=True,
                         env={k:v for k,v in os.environ.items() if k.upper() != "PSMODULEPATH"},
                         creationflags=subprocess.CREATE_NO_WINDOW)
    check(run.returncode == 0 and (tools/"encode.exe").is_file(),
          "Could not build the video tool. Check Windows Media features and rebuild the Xbox game. " +
          run.stderr.decode(errors="replace")[-320:])
    return tools


def build(root, xbox_iso, ps3_iso):
    out = game_root(root)
    game = root / ".local/game"
    check((game/"default.xex").is_file() and checksum(game/"default.xex") == XEX_SHA256,
          "Build the Xbox game first in this launcher")
    check(xbox_iso.resolve() != ps3_iso.resolve(), "Choose a different ISO for each console")
    out.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out) as work, ps3_iso.open("rb") as disc:
        stage = Path(work) / "pack"
        stage.mkdir()
        base = Disc(xbox_iso)
        with base.stream:
            files = {e["path"].lower(): e for e in base.inventory() if not e["directory"]}
            def xbox(name):
                e = files.get(name)
                check(e and e["bytes"] < 16*1024*1024, "Wrong Xbox image or missing " + name)
                return base.read(e["iso_offset"], e["bytes"])

            verified(xbox("default.xex"), XEX_SHA256, "Xbox edition")
            directory = joliet(disc)
            def ps3(name, limit=16*1024*1024):
                item = directory.get(name)
                check(item and 0 < item[1] <= limit, "Missing or invalid PS3 file " + name)
                disc.seek(item[0])
                data = disc.read(item[1])
                check(len(data) == item[1], "Truncated PS3 disc")
                return data

            changes = {}
            for key, info in SCENES.items():
                name = "Event/Lua/" + key + ".out"
                check(checksum(game/name) == info[4], "Xbox event files differ from this build")
                changes[name] = splice(key, xbox(name.lower()), ps3(name.lower()))
            changes["text/movie06.bin"] = verified(ps3("movie/en/movie06.bin"), SUBTITLE, "subtitle")
            for name, value in changes.items():
                dest = stage / "clips" / name
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(value)

            def binder(name):
                index = "ps3battle" if name.startswith("battle/") else name
                return verified(ps3(name), TABLES[index], "PS3 " + name)
            roster, counts = merge_tables(lambda n: verified(xbox(n), TABLES[n], n),
                                          binder, stage/"offline")
            bundles = {i: ps3(f"chr/c{i}comp.bnd", 5*1024*1024) for i in roster}
            verified(b"".join(bundles.values()), CHARACTERS, "PS3 character data")
            characters = stage / "offline/chr"
            characters.mkdir()
            details = {}
            for i, blob in bundles.items():
                details[i] = inspect_character(blob, i)
                (characters/f"c{i}comp.bnd").write_bytes(blob)
            extra = sorted(k for k in directory.keys()-files.keys() if k.startswith("map/") and k.endswith(".rmb"))
            tools = prepare_movie_tools(root)
            durations = {}
            for key, name in MOVIES.items():
                data = ps3("movie/" + key + ".pam", 200*1024*1024)
                durations[key] = convert(data, key, stage/"clips"/name, tools/"ffmpeg.exe", tools/"encode.exe")
                del data
            receipt = {"version": 1, "xbox": "555307E6", "ps3": "BLUS30028",
                       "movies": durations, "golems_offline": roster, "rows_added": counts,
                       "models": details, "unverified_map_sequences": extra,
                       "files": {n: checksum(stage/"clips"/n) for n in [*PAYLOAD, *MOVIES.values()]}}
            add_campaign(root, stage, ps3_iso, receipt)
            try:
                from golem_turntable import prepare
                prepare(root/".local", stage/"campaign", extra=True)
            except Exception as exc:
                print(f"Optional 3D previews unavailable: {exc}", file=sys.stderr)
            (stage/"report.json").write_text(json.dumps(receipt, indent=2), encoding="utf-8")
            token = uuid.uuid4().hex
            stage.rename(out / token)
            return {"token": token, "golems": len(roster), "movies": len(SCENES)}


def game_files(folder, prefix=""):
    # Roots are resolved by prepare. Refuse redirects below them, including
    # Windows junctions, without reopening every ancestor for every file.
    with os.scandir(folder) as entries:
        for entry in entries:
            info = entry.stat(follow_symlinks=False)
            check(not (getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT)
                  and not stat.S_ISLNK(info.st_mode), "External game link")
            name = prefix + entry.name
            if stat.S_ISDIR(info.st_mode):
                yield from game_files(entry.path, name + "/")
            else:
                check(stat.S_ISREG(info.st_mode), "Unexpected game file")
                yield name, entry.path


def verify_view(folder, mapping):
    pending = set(mapping)
    for name, path in game_files(folder):
        key = name.lower()
        check(key in pending, "Scene folder contents changed. Reimport both discs.")
        pending.remove(key)
        # Windows DirEntry metadata may lack the file ID. Check real hard links.
        check(os.path.samefile(path, mapping[key][1]), "Game changed. Reimport both discs.")
    check(not pending, "Scene folder contents changed. Reimport both discs.")


def prepare(root, token, texture="", campaign=False):
    # Keep hashes local to one Play click. Overlap large reads with the
    # directory walk, but never publish a view until every check passes.
    with ThreadPoolExecutor(max_workers=4) as pool:
        return _prepare(root, token, texture, campaign, pool)


def _prepare(root, token, texture, campaign, pool):
    checks = []

    def verify(path, expected, message):
        checks.append((pool.submit(checksum, path), expected, message))

    out = game_root(root)
    check(len(token) == 32 and all(c in "0123456789abcdef" for c in token), "Invalid content selection")
    pack = out / token
    check(pack.resolve() == pack, "Linked content folder")
    receipt = json.loads((pack/"report.json").read_text(encoding="utf-8"))
    assets = receipt["files"]
    check(receipt["version"] in (1, 2) and set(assets) == set(PAYLOAD) | set(MOVIES.values()),
          "Incomplete scene pack")
    for name, digest in assets.items():
        file = pack/"clips"/name
        check(file.resolve() == file and PAYLOAD.get(name, digest) == digest,
              "Scene pack changed. Import both discs again.")
        verify(file, digest, "Scene pack changed. Import both discs again.")
    base = root/".local/game"
    if texture:
        from texture_packs import prepare as textures
        base = Path(textures(root, texture)["game_root"]).resolve()
    check(checksum(base/"default.xex") == XEX_SHA256, "Unexpected game version")
    for key, info in SCENES.items():
        check(checksum(base/"Event/Lua"/(key+".out")) == info[4], "Unsupported event script")
    # The original developer install uses a junction. Only read its resolved game
    # folder. Keep the writable overlay under the verified installation root.
    base = base.resolve(strict=True)
    linkset = pack / (("dual-" if campaign else "view-") + (texture or "original"))
    # Use a distinct view so neither the original map nor existing hard links
    # are edited. Custom user packs always take precedence.
    panels = root/".local/atrium-v1.bnd"
    use_panels = campaign and not texture and panels.is_file()
    if use_panels:
        from university_panels import MAP, ORIGINAL
        use_panels = (panels.resolve() == panels and checksum(base/MAP) == ORIGINAL
                      and checksum(panels) == "973c7ceb85e02ec3c1e7bed8d7104a1309b91b394b15653cb77810cc50732a16")
        if use_panels:
            linkset = pack/"dual-atrium-v1"
    npc_dir = root/".local/npc-mips-v1"
    use_npcs = campaign and not texture and (npc_dir/"report.json").is_file()
    if use_npcs:
        linkset = pack/(linkset.name+"-npc1")
    arena = root/".local/arena-faces-v1.bnd"
    use_arena = campaign and not texture and arena.is_file()
    if use_arena:
        import arena_faces
        check(arena.resolve() == arena and checksum(base/arena_faces.MAP) == arena_faces.ORIGINAL
              and checksum(arena) == "a28ffe5e2541c492559576c8cf7f5c19c3cc77e29896703c9719cf3d4b2c8796",
              "Arena overlay mismatch")
        linkset = pack/(linkset.name+"-arena1")
    title = root/".local/title-hd-v1.xpr"
    # The ti_08 sprite has pixel UVs. Only enable the texture and its
    # matching source rectangle together, never the similarly sized ti_05.
    layout = root/".local/title-hd-v1.mrb"
    use_title = (campaign and not texture and title.is_file() and title.resolve() == title
                 and layout.is_file() and layout.resolve() == layout
                 and checksum(base/"menu/TITLE.mrb") == "85c468c6618918d6bd5bb0a68c3a9f53250b9fc3f466106be44b83dfea4e86fb"
                 and checksum(layout) == "9400e3eca237da5e0e2629bc8c0cc10b640881800b29ef0e43cd1c91ca3fb420"
                 and checksum(base/"menu/TITLE.xpr") == "a2c65bb71daef3f1222da3ce6533d5c736876a56956449313c0fb2ee886ed158"
                 and checksum(title) == "fe90b597f8d5c97e2fe74e20063158a4e9c97d556b9b3aabc7f24b4e554eee51")
    if use_title:
        linkset = pack/(linkset.name+"-title2")
    check(linkset.resolve() == linkset, "Linked overlay directory")
    mapping = {n.lower(): (n, pack/"clips"/n) for n in assets}
    if campaign:
        changes = receipt.get("campaign", {})
        check(receipt["version"] == 2 and "param/initparam.bnd" in changes and
              all(f"chr/c{i}comp.bnd" in changes for i in range(7200,7500,10)),
              "Import both discs again to add the golem campaign.")
        for name, digest in changes.items():
            source = pack/"campaign"/name
            check(source.resolve() == source and source.is_relative_to(pack/"campaign") and
                  name.lower() not in mapping,
                  "Campaign files changed. Import both discs again.")
            verify(source, digest, "Campaign files changed. Import both discs again.")
            mapping[name.lower()] = (name,source)
    if use_title:
        mapping.setdefault("menu/title.mrb", ("menu/TITLE.mrb", layout))
        mapping.setdefault("menu/title.xpr", ("menu/TITLE.xpr", title))
    if use_panels:
        mapping.setdefault(MAP, (MAP, panels))
    if use_arena:
        mapping.setdefault(arena_faces.MAP, (arena_faces.MAP, arena))
    if use_npcs:
        from npc_mips import NPCS
        check(npc_dir.resolve() == npc_dir, "Linked NPC folder")
        variants = json.loads((npc_dir/"report.json").read_text())
        for key in NPCS:
            filename = f"c{key:04}comp.bnd"
            name = "chr/"+filename
            source = npc_dir/filename
            old, new, _ = variants[filename]
            check(source.resolve() == source, "NPC texture overlay mismatch")
            verify(base/name, old, "NPC texture overlay mismatch")
            verify(source, new, "NPC texture overlay mismatch")
            mapping.setdefault(name, (name,source))
    for name, path in game_files(base):
        mapping.setdefault(name.lower(), (name, path))
    existing = linkset.exists()
    if existing:
        verify_view(linkset, mapping)
    for job, digest, message in checks:
        check(job.result() == digest, message)
    if not existing:
        with tempfile.TemporaryDirectory(dir=pack) as work:
            temp = Path(work)/"game"
            for name, source in mapping.values():
                dest = temp/name
                dest.parent.mkdir(parents=True, exist_ok=True)
                os.link(source, dest)
            temp.rename(linkset)
    return {"game_root": str(linkset)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("build", "prepare"))
    parser.add_argument("--root", required=True, type=Path)
    parser.add_argument("--xbox", type=Path)
    parser.add_argument("--ps3", type=Path)
    parser.add_argument("--token", default="")
    parser.add_argument("--texture", default="")
    parser.add_argument("--campaign", action="store_true")
    args = parser.parse_args()
    root = args.root.resolve(strict=True)
    check((root/"enchantedarmsrecomp_manifest.toml").is_file(), "Missing game installation")
    if args.action == "build":
        check(args.xbox and args.ps3, "Select both images")
        result = build(root, args.xbox, args.ps3)
    else:
        result = prepare(root, args.token, args.texture, args.campaign)
    print(json.dumps(result))


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        print(json.dumps({"error": str(error)}))
        sys.exit(1)
