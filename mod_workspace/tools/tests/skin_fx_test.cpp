// Offline check of skin_fx.h against tools/skin_sheet_fx.py (needs your own game files).
//   g++ -std=c++20 -O2 -I mod_workspace/recomp_build/pkg/src/src mod_workspace/tools/tests/skin_fx_test.cpp -o skin_fx_test
//   skin_fx_test <fx id> <sheet.csr>...   -> "<name> <fnv1a>" per sheet, same as skin_sheet_fx.py --hash
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "skin_fx.h"

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: %s <fx id> <sheet.csr>...\n", argv[0]);
    return 2;
  }
  const int fx = std::atoi(argv[1]);
  for (int a = 2; a < argc; ++a) {
    std::ifstream in(argv[a], std::ios::binary);
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (buf.size() != harmony::skin_fx::kCsrFileSize) {
      std::fprintf(stderr, "%s: %zu bytes, expected %zu\n", argv[a], buf.size(),
                   harmony::skin_fx::kCsrFileSize);
      return 1;
    }
    harmony::skin_fx::ApplyToPixels(fx, buf.data() + harmony::skin_fx::kCsrHeader);
    uint64_t h = 0xCBF29CE484222325ull;
    for (uint8_t b : buf) h = (h ^ b) * 0x100000001B3ull;
    std::string name = argv[a];
    const auto slash = name.find_last_of("/\\");
    if (slash != std::string::npos) name = name.substr(slash + 1);
    std::printf("%s %016llx\n", name.c_str(), static_cast<unsigned long long>(h));
  }
  return 0;
}
