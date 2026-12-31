# stb_image (vendored)

- Upstream: https://github.com/nothings/stb
- File: `stb_image.h` v2.34, commit `21866938dc8288aec83f31bb02e655a0d3847cd7` (2026-12-11), unmodified.
  sha256 `dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020`
- License: public domain (Unlicense) OR MIT, at your option — see `LICENSE` (upstream file, unmodified).

Used by `engine/asset/ImageLoader.h` for JPEG decoding only (`STBI_ONLY_JPEG`,
`STBI_NO_STDIO`, `STB_IMAGE_STATIC`). It replaced an in-tree "simplified"
baseline decoder that had no bounds checks (stack/heap overflows on malformed
files, found while fixing audit finding A-01) and could not decode chroma-
subsampled JPEGs. PNG, BMP and TGA are still decoded by FM's own code.

To update: replace `stb_image.h` with a newer upstream release, update the
commit / sha256 above, and run `tests/image_loader_fuzz_test.cpp`,
`tests/wasm_abi_fuzz_test.cpp` and `tests/opensource_port_test.cpp`.
