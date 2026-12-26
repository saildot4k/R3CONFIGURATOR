#include "button.hpp"
#include <cstdio>
#include <cstring>
#include <png.h>
#include <vector>

int main(int argc, char **argv) {
  if ((argc != 4 && argc != 5) || (argc == 5 && std::strcmp(argv[4], "--button"))) {
    std::fprintf(stderr, "Usage: png2texture input.png output.cpp name [--button]\n");
    return 1;
  }
  png_image png = {};
  png.version = PNG_IMAGE_VERSION;
  if (!png_image_begin_read_from_file(&png, argv[1])) {
    std::fprintf(stderr, "%s: %s\n", argv[1], png.message);
    return 1;
  }
  if (png.width > 1024 || png.height > 1024) {
    std::fprintf(stderr, "%s: exceeds the GS texture limit of 1024x1024\n", argv[1]);
    png_image_free(&png);
    return 1;
  }
  png.format = PNG_FORMAT_RGBA;
  std::vector<unsigned char> rgba(PNG_IMAGE_SIZE(png));
  if (!png_image_finish_read(&png, nullptr, rgba.data(), 0, nullptr)) {
    std::fprintf(stderr, "%s: %s\n", argv[1], png.message);
    return 1;
  }

  // GS PSMCT32 uses little-endian RGBA with 0x80 as fully opaque.
  std::vector<unsigned> pixels(png.width * png.height);
  for (size_t i = 0; i < pixels.size(); ++i) {
    const auto *p = &rgba[4 * i];
    pixels[i] = p[0] | (p[1] << 8) | (p[2] << 16) | (((p[3] + 1u) / 2) << 24);
  }
  if (argc == 5 && png.width == 32 && png.height == 32) r3::prepareButton(pixels.data());

  auto *out = std::fopen(argv[2], "w");
  if (!out) {
    std::perror(argv[2]);
    return 1;
  }
  // DMA transfers whole quadwords. Pad the last one for odd-sized images.
  std::fprintf(out, "#include \"textures.hpp\"\nnamespace r3::textures {\n"
                    "alignas(128) static unsigned pixels[%zu] = {\n", (pixels.size() + 3) / 4 * 4);
  for (size_t i = 0; i < pixels.size(); ++i)
    std::fprintf(out, "0x%08x,%c", pixels[i], i % 8 == 7 ? '\n' : ' ');
  std::fprintf(out, "\n};\nconst Texture %s{%u, %u, pixels};\n}\n", argv[3], png.width, png.height);
  bool failed = std::ferror(out);
  if (std::fclose(out) || failed) {
    std::perror(argv[2]);
    std::remove(argv[2]);
    return 1;
  }
  return 0;
}
