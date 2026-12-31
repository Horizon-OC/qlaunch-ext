/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
/* The decoder for the pictures of the layouts (PNG) and for title icons (JPEG). */

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ASSERT(x)
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_FAILURE_STRINGS
#include "../../../src/third_party/stb_image.h"
