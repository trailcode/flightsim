# `tiles` imagery decode

Developer reference for JPEG/PNG bytes from the tile cache -> RGBA8 for WebGPU upload. API: [`decoder_imagery.h`](../decoder_imagery.h), [`decoder_imagery.cpp`](../decoder_imagery.cpp).

Maintainers: update this file when decode formats or the `Image_rgba` contract change (see [agents/conventions/token-lean.md](../../agents/conventions/token-lean.md#developer-docs-in-srcdoc)). Overview: [architecture.md](architecture.md).

## API

- `Image_rgba` -- width, height, tightly packed RGBA bytes
- `decode_image_rgba(bytes, out, error)` -- stb_image in-memory decode, force 4 channels

Called from `Globe_renderer::rebuild_tile_` when a Ready imagery source is available. Failure leaves the GPU tile on the placeholder texture until a good decode arrives.

## Naming

Canonical stem is **`decoder_imagery`** (kind then detail). Prefer this over legacy `imagery_decoder` names; see [agents/conventions/file-naming.md](../../agents/conventions/file-naming.md).

## Related

- [tile_cache.md](tile_cache.md)
- [globe_renderer.md](globe_renderer.md) -- sRGB vs Unorm upload format
