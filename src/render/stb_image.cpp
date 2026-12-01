// The stb_image implementation is compiled once, here. Only PNG support is needed.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
// GCC 13 with optimization, the MinGW-w64 compiler of the Windows release, warns that stb_image may use the transparent
// color of a 16-bit PNG (`tc16`) uninitialized. It can't: the color is read only after its chunk has set it.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#include <stb_image.h>
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
