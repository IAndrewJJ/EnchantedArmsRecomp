"""Read-only checks for saves from the isolated local golem test."""
import argparse
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from golem_preview import IDS
from ps3_tables import check, u32


def audit(data):
    start = data.index(b"CARR\x00\x00\x00\x10")
    end = start+16+u32(data, start+12)
    count = u32(data, start+16)
    check(0 < count <= 256 and end <= len(data), "Invalid character array")
    pos = start+80
    state = {}
    for _ in range(count):
        check(data[pos:pos+8] == b"CHAR\x00\x00\x00\x10", "Invalid character record")
        owned, key, level = struct.unpack_from(">III", data, pos+80)
        check(key not in state, "Duplicate character ID")
        state[key] = (owned, level)
        pos += 16+u32(data, pos+12)
    check(pos <= end and data[pos:pos+4] == b"ITEM", "Missing item section")
    return state


def main(root):
    check((root/".local/golem-test.txt").is_file(), "Select the separate Golem Test folder")
    found = False
    for path in (root/"Saves").rglob("fromsoftware.txt"):
        if path.stat().st_size <= 1024:
            continue
        found = True
        state = audit(path.read_bytes())
        present = {k for k in IDS if k+9 in state}
        joined = {k for k in present if state[k+9][0] == 1}
        print(path.relative_to(root), "Characters", len(state), "PS3 records", len(present),
              "Joined", len(joined), "Chimera (state, level)", state.get(7209))
        if len(present) != len(IDS):
            print("Missing IDs", sorted(set(IDS)-present))
    if not found:
        print("No game saves yet")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    main(parser.parse_args().root)
