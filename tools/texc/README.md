# texc

Packs the image(s) named by a texture definition (`.tex`) into a texture package (under the same `.tex` name) that stores GPU-ready
data. Images are decoded with stb_image as 4 channels, then block-compressed (see [Formats](#formats)).

```
texc -o <output.tex> [--depfile <file>] [--root <assets folder>] [--target desktop|android] <input.tex>
texc --dump <package.tex>
```

- `--root` is the assets folder that paths starting with `/` are relative to. The asset build passes it.
- `--target` is the GPU family whose format table is used (`desktop`, the default, or `android`).
- `--depfile` lists the `.tex` file and every source image, so editing an image repacks it.
- `--dump` prints a package's header: type, format, size, stored levels, the generate-mipmaps flag, the swizzle applied when sampled, data size.

It is run by the asset build (`build/README.md`): every `.tex` file in `assets/` (`assets/<dir>/<name>.tex`) is packed into `<build>/assets/<dir>/<name>.tex`. Its source images are copied
into the build too, like any other file.

## Format

Strict JSON (quoted keys and strings); `//` and `/* */` comments are allowed. Unknown properties are errors.

```
{
    "source": "bricks_normal.png",
    "usage": "normal",
    "quality": "high"
}
```

| Property  | Type             | Default | Meaning |
|-----------|------------------|---------|---------|
| `source`  | string           |         | Image path, relative to the `.tex` file, or to the assets folder if it starts with `/` (`"/textures/yokohama/yokohama.jpg"`). For a cubemap, the base path of the six faces: `sky.jpg` reads `sky_px.jpg`, `sky_nx.jpg`, `sky_py.jpg`, `sky_ny.jpg`, `sky_pz.jpg`, `sky_nz.jpg`. |
| `faces`   | array of 6 strings |       | Cubemap only, instead of `source`: the faces in the order +x, -x, +y, -y, +z, -z. Paths as for `source`. |
| `type`    | `"2d"` \| `"cubemap"` | `"2d"` | Cubemap faces must be square and all the same size and format. |
| `layout`  | `"faces"` \| `"equirectangular"` | `"faces"` | Cubemap only. `equirectangular`: `source` is one equirectangular (latitude/longitude) image, resampled into the six faces with the mapping `lightc` prefilters with, so a skybox matches the reflections baked from the same image. |
| `size`    | int              | width / 4 | Equirectangular only: the face size. |
| `usage`   | `"color"` \| `"normal"` \| `"hdr"` | `"hdr"` for an HDR source (`.hdr`), else `"color"` | What the texture holds, which picks its format (below). `hdr` needs an HDR source, and an HDR source needs `hdr`. |
| `quality` | `"low"` \| `"normal"` \| `"high"` | `"normal"` | Picks the format (below) and the encoder's effort. |
| `alpha`   | bool             | detected | Color only. Whether the texture uses alpha. Unset, texc scans the pixels: alpha is used if any texel's alpha is below 255. `false` drops the alpha of an image that has some. |
| `srgb`    | bool             | `true`  | Color only. Whether the color is sRGB. `false` for linear data (metallic/roughness, masks). |
| `format`  | `"bc1"` \| `"bc3"` \| `"bc4"` \| `"bc5"` \| `"bc6h"` \| `"bc7"` \| `"astc4x4"` \| `"astc6x6"` \| `"astc8x8"` \| `"rgba8"` \| `"rg11b10f"` \| `"rgba16f"` \| `"rgba32f"` | | Overrides the format table, unless the target does not support the format (`desktop` has no `astc*`, `android` has no `bc*` or `rgba32f`). The sRGB variant is picked from `srgb`; a format without one (`bc4`, `bc5`) needs `"srgb": false`. `bc6h`, `rg11b10f`, `rgba16f` and `rgba32f` need `"usage": "hdr"`, the others need an LDR source. |
| `mipmaps` | bool \| `"offline"` | `true`  | `true`: only level 0 is stored and the package is flagged for the chain to be generated at load time, except for block-compressed formats, which can't be filtered once compressed, and `rg11b10f`, which GPUs need not be able to blit to: for those texc generates the chain, as with `"offline"`. `"offline"`: texc box-filters the whole chain (sRGB color in linear space, each face of a cubemap on its own) and stores every level. `false`: level 0 only. |

## Formats

Textures are block-compressed with the encoders of [basis_universal](https://github.com/BinomialLLC/basis_universal)
(submodule `third_party/basis_universal`, pinned to v2.50, only linked by texc), and ASTC with Arm's
[astc-encoder](https://github.com/ARM-software/astc-encoder) (submodule `third_party/astc-encoder`, pinned to 5.7.1,
only linked by texc, built for the host CPU's SIMD backend). The format is chosen from the
texture's intent, not named in the `.tex` file: `TextureFormats.cpp` holds one table per target (`--target`), and the first row that matches the usage, quality and alpha wins. Color formats get their sRGB
variant when `srgb` is true.

| Target    | Usage    | Quality         | Alpha   | Format |
|-----------|----------|-----------------|---------|--------|
| `desktop` | `color`  | `low`, `normal` | no      | `bc1` |
| `desktop` | `color`  | `low`, `normal` | yes     | `bc3` |
| `desktop` | `color`  | `high`          | any     | `bc7` |
| `desktop` | `normal` | any             |         | `bc5` (x and y; z is rebuilt when sampled) |
| `desktop` | `hdr`    | any             |         | `bc6h` |
| `android` | `color`  | `low`           | any     | `astc8x8` |
| `android` | `color`  | `normal`        | any     | `astc6x6` |
| `android` | `color`  | `high`          | any     | `astc4x4` |
| `android` | `normal` | `low`, `normal` |         | `astc6x6` (x in rgb, y in alpha; see below) |
| `android` | `normal` | `high`          |         | `astc4x4` |
| `android` | `hdr`    | any             |         | `rg11b10f` (no alpha) |

The quality also sets the effort: BC1 uses basisu's high and higher quality modes at `normal` and `high`; BC7 uses
the real-time bc7f packer at `low`, and bc7e at its fast and slow levels at `normal` and `high`; BC6H tries more
endpoint modes and partitions as the quality rises. BC4/BC5 have one setting. ASTC uses astcenc's `fast`, `medium`
and `thorough` presets. An ASTC color texture without alpha is encoded with alpha 1, which costs no bits.

A normal map stores only x and y in RG; z has to be rebuilt when it is sampled (`unpackNormalMap(texel)` in a
material, `tools/matc/README.md`). ASTC has no two-channel mode, so an ASTC normal map stores x in rgb and y in
alpha (astcenc's normal map mode), and its package carries the swizzle `r=r, g=a`, which the engine applies when
sampling so that materials read x and y from rg on every target. The BC formats need a GPU with BC texture support,
the ASTC ones a GPU with ASTC LDR support (every Vulkan Android device).
