# Generic image conversion engine (FuseX)

Use the existing `spectranext_enginecall(input, output, operation)` API. Input is
an XFS mount/file specification such as `2:/cover.png`; output is a RAM XFS file.
Parent output directories must already exist. The engine does no site parsing,
URL-file interpretation, cache management, or application preset selection.

```
image WIDTH HEIGHT [scr] [resize=bilinear] [contrast=VALUE] [gamma=VALUE] [dither=VALUE]
```

Options may appear in any order. Unknown, repeated, empty, non-finite and
out-of-range options return -3 before reading or modifying files.

| Option | Omitted | Supported values |
| --- | --- | --- |
| `resize` | No resize; source dimensions must match WIDTH/HEIGHT | `bilinear`: preserve aspect ratio, centre, pad with black |
| `contrast` | 1 (neutral) | 0–4; `(channel - 128) * contrast + 128`, then clamp |
| `gamma` | 1 (neutral) | 0.1–4; `255 * pow(channel / 255, gamma)` |
| `dither` | 0 (off) | 0–1; strength of serpentine Floyd–Steinberg error diffusion |

Processing order is resize, contrast, gamma, Spectrum colour selection, dithering.
The Spectrum palette and shared ink/paper/BRIGHT constraints are fixed. RGB
colour-distance weights remain 30:59:11. No sharpening or other implicit filter.

To reproduce the previous app appearance, the application passes:

```
image 112 80 resize=bilinear contrast=1.1 gamma=0.9 dither=0.35
```

This is intentionally different from the old *implicit* defaults. Existing callers
that want the old appearance must supply all four options. This change is in
FuseX/libfusex; it has not been ported to the firmware engine.

PNG/JPEG inputs are limited to 4 MiB and 1,048,576 decoded pixels, with a maximum
source dimension of 4096. Target width is 1–256 and height 1–192. Without resize,
a source/target dimension mismatch returns -3. Decode, memory and I/O failures
return -2; success is 0.

Output has no header. Default layout is row-major bitmap bytes (MSB left), then
row-major attributes. With `stride=ceil(WIDTH/8)` and `rows=ceil(HEIGHT/8)`, bitmap
size is `stride*rows*8` and total size is `stride*rows*9`. Padding completes 8×8
cells. `scr` is permitted only with 256×192 and writes the standard 6912-byte
Spectrum screen layout.

`tests/resource-engines/image_options.py` checks explicit-preset hashes captured
from the old converter, neutral defaults, each control independently, option
ordering, validation and limits. `aitest/itch_image_options.py CATALOGUE_FILE`
boots the real TAP with an explicitly seeded saved catalogue and captures a live
mounted-cover conversion in `build/itch-tests/image-options-app/`.
