"""Check the appearance hook against synthetic and optional local variant tables."""
from pathlib import Path
import os
import struct
import subprocess
import tempfile
import unittest


class PaletteTests(unittest.TestCase):
    def test_hook(self):
        root = Path(__file__).resolve().parents[1]
        source = (root / "src/scene_dispatch.cpp").read_text()
        function = source[source.index("void EACharacterPalette("):].split("\n}", 1)[0] + "\n}"
        cases = [(i, n) for n in range(1, 128) for i in range(n)]
        if os.getenv("EA_PALETTE_TABLE"):
            data = Path(os.environ["EA_PALETTE_TABLE"]).read_bytes()
            def word(offset):
                return struct.unpack_from(">I", data, offset)[0]
            for i in range(word(4)):
                start = word(48 + 4 * i)
                for j in range(word(start + 4)):
                    row = word(start + 8) + j * 36
                    cases.extend(zip(data[row+20:row+25], data[row+25:row+30]))
        with tempfile.TemporaryDirectory() as tmp:
            test = Path(tmp) / "palette.cpp"
            exe = test.with_suffix(".exe")
            test.write_text("""#include <cassert>
#include <cmath>
#include <iostream>
#define REXLOG_INFO(...)
struct PPCRegister { double f64; };
""" + function + """
int main() {
  int i, n;
  while (std::cin >> i >> n) {
    PPCRegister a{double(i)}, b{double(n-1)};
    EACharacterPalette(a,b);
    float value=float(a.f64/b.f64);
    assert(std::isfinite(value));
    assert(value==(n==1 ? 0.f : float(i)/float(n-1)));
  }
}
""")
            subprocess.run(["clang++", "-std=c++20", "-fuse-ld=lld", test, "-o", exe], check=True)
            subprocess.run([exe], input="".join(f"{i} {n}\n" for i,n in cases), text=True, check=True)


if __name__ == "__main__":
    unittest.main()
