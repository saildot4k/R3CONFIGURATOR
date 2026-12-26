#include "glyphs.hpp"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

int main(int argc, char **argv) {
  if (argc != 3) return 1;
  std::ifstream input(argv[1], std::ios::binary);
  std::vector<unsigned char> bytes(std::istreambuf_iterator<char>{input}, {});
  std::ofstream output(argv[2], std::ios::binary);
  FT_Library library;
  FT_Face face;
  if (bytes.empty() || FT_Init_FreeType(&library) ||
      FT_New_Memory_Face(library, bytes.data(), bytes.size(), 0, &face)) return 1;
  int count = 0;
  for (unsigned size : {18, 12}) {
    if (FT_Set_Pixel_Sizes(face, 0, size)) return 1;
    for (int i = 0; i < r3::glyphCount; ++i) {
      auto code = r3::glyphCode(i);
      if (!code) continue;
      if (!FT_Get_Char_Index(face, code) || FT_Load_Char(face, code, FT_LOAD_RENDER)) {
        std::fprintf(stderr, "Failed to render U+%04X at %u px in %s\n", code, size, argv[1]);
        return 1;
      }
      auto g = face->glyph;
      auto &b = g->bitmap;
      output << code << ' ' << g->advance.x << ' ' << g->bitmap_left << ' ' << g->bitmap_top
             << ' ' << b.width << ' ' << b.rows << '\n';
      for (unsigned y = 0; y < b.rows; ++y)
        output.write(reinterpret_cast<char *>(b.buffer + y * b.pitch), b.width);
      ++count;
    }
  }
  FT_Done_Face(face);
  FT_Done_FreeType(library);
  output.close();
  std::printf("%d glyphs rendered from %s\n", count, argv[1]);
  return output ? 0 : 1;
}
