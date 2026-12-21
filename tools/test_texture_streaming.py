"""Exercise the actual renderer patch expressions without requiring a game ISO."""
import json
from pathlib import Path
import subprocess
import tempfile
import unittest


class StreamingTests(unittest.TestCase):
    def test_bounds_and_queue(self):
        root = Path(__file__).resolve().parents[1]
        recipe = json.loads((root / "renderer/patches/texture-streaming.json").read_text())
        edits = [edit["after"] for f in recipe["files"] for edit in f["replacements"]]
        def snippet(marker):
            result, = [e for e in edits if marker in e]
            return result

        program = """
#include <initializer_list>
#include <cassert>
#include <cstdint>
struct SharedMemory { static constexpr uint32_t kBufferSize = 512u << 20; };
bool check(uint32_t start, uint32_t length_unscaled, uint32_t draw_resolution_scale_area,
           uint64_t expected) {
  uint64_t first_scaled = uint64_t(start) * draw_resolution_scale_area;
  uint64_t length_scaled_alignment_bits = 15;
""" + snippet("const uint64_t scaled_bytes") + """
  assert(last_scaled == expected);
  return true;
}
struct FakeQueue {
  int result, registered = 0;
  int Signal(FakeQueue*, unsigned) {return result;}
  int SetEventOnCompletion(unsigned, int) {++registered;return 0;}
  unsigned GetCompletedValue(){return 3;}
};
#define SUCCEEDED(x) ((x) >= 0)
constexpr int WAIT_OBJECT_0 = 0, INFINITE = -1;
int waits = 0;
int WaitForSingleObject(int,int){++waits;return WAIT_OBJECT_0;}
bool await_queue(FakeQueue* direct_queue){
  auto queue_operations_since_submission_fence_=direct_queue;
  unsigned fence_value=3;
  int fence_completion_event_=1;
""" + snippet("Signal returns S_OK") + """
    return true;
  }
  return false;
}
int main(){
  for(unsigned scale : {1u, 4u, 9u, 16u}){
    uint64_t end=uint64_t(SharedMemory::kBufferSize)*scale;
    assert(check(SharedMemory::kBufferSize-4096,4096,scale,end-1));
    assert(check(0,4096,scale,4096*scale-1));
    assert(check(0,1,scale,15));
  }
  assert(!check(SharedMemory::kBufferSize-1,1,4,0));
  FakeQueue ok{0}, failed{-1};
  assert(await_queue(&ok) && ok.registered==1 && waits==1);
  assert(!await_queue(&failed) && !failed.registered && waits==1);
}
"""
        with tempfile.TemporaryDirectory() as temp:
            source = Path(temp) / "stream.cpp"
            source.write_text(program)
            exe = source.with_suffix(".exe")
            subprocess.run(["clang++", "-std=c++20", "-fuse-ld=lld", source, "-o", exe], check=True)
            subprocess.run([exe], check=True)


if __name__ == "__main__":
    unittest.main()
