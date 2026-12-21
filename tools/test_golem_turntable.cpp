#include <filesystem>
#include <fstream>
#include <iostream>

#include "../src/golem_turntable.h"
using ea::book::Turntable;

int main() {
  unsigned count = 0;
  for (auto& file : std::filesystem::directory_iterator(".local/golem-models-v2")) {
    if (file.path().extension() != ".bin") continue;
    try {
      Turntable model;
      std::ifstream input(file.path(), std::ios::binary);
      std::vector<uint8_t> bytes(file.file_size());
      input.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
      model.load(bytes);
      std::vector<uint32_t> previous;
      for (float angle : {3.42f, 1.57f, -.35f}) {
        model.render(angle, angle < 0 ? .7f : angle < 2 ? 2.8f : 1.f);
        const auto& pixels = model.pixels;
        if (pixels == previous ||
            std::count_if(pixels.begin(), pixels.end(), [](auto c) { return c != 0; }) < 500)
          throw std::runtime_error("Empty or stationary preview");
        previous = pixels;
      }
      bytes.pop_back();
      try {
        model.load(bytes);
        return 1;
      } catch (const std::runtime_error&) {
        // Truncated local caches must take the portrait fallback.
      }
      ++count;
    } catch (const std::exception& e) {
      std::cerr << file.path() << " " << e.what() << std::endl;
      return 1;
    }
  }
  std::cout << count << " previews passed" << std::endl;
  return count ? 0 : 1;
}
