# stb_image

- File: `stb_image.h` v2.34, unmodified.
- Source: https://github.com/nothings/stb (`stb_image.h` on master), downloaded 2026-12-18.
- Author: Sean Barrett and contributors.
- Licence: MIT or public domain (Unlicense), at the user's choice; see the end of `stb_image.h`.
- Approved for Phase 5V (art pass) on 2026-12-18.

Used only by `src/core/image/Image.cpp` (`decodePng`), compiled with `STBI_ONLY_PNG`. It decodes our own asset files.
stb_image is not hardened against malicious input, so it must never decode untrusted data.
