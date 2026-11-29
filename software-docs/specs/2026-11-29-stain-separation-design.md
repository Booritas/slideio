# Stain separation (colour deconvolution) — design

Date: 2026-11-29
Status: draft for approval
Repos touched: `slideio` (library), `slideio-python` (binding)

## Intent

Split a brightfield RGB slide into one channel per stain — Hematoxylin, Eosin,
DAB — holding the *amount* of that stain at each pixel. Three uses drive it:

1. **View** the hematoxylin (or any stain) channel in slideio-view.
2. **Measure** stain amounts (mean, integrated, thresholded areas).
3. **Feed later analysis** — slideio-processor operations read the stain channel
   instead of RGB (nucleus segmentation on hematoxylin, DAB positivity, …).

All three need the real numbers, so the output is the stain amount in
optical-density (OD) units as `float32`, not a rendered "hematoxylin-only" RGB
picture.

It is a transformation in slideio's `transformer` module, so it is computed
lazily per block at any zoom level, composes with the other transformations
through `transform_scene`, and every consumer of slideio (viewer, processor,
Python) gets it without new plumbing. The colour-management spec
(`2026-09-12-color-icc-api-design.md`, "Extension: stain normalisation") already
reserved this place for it.

## Goals

- A `StainSeparation` transformation implementing Ruifrok–Johnston colour
  deconvolution with a **fixed, known** stain matrix.
- Built-in presets: H&E, H-DAB, H&E-DAB (HED).
- A custom matrix of two or three stain vectors.
- Output channels carry the stain names ("Hematoxylin", "Eosin", …), visible
  through `getChannelName` on the transformed scene.
- Python binding (`slideio.StainSeparation`).

## Non-goals

- Estimating stain vectors per slide (Macenko, Vahadane). That needs
  whole-slide sampling and belongs in slideio-processor; it will produce a
  matrix that is then handed to this transformation as a custom matrix.
- Stain normalisation (Reinhard, Macenko-normalise) — mapping one slide's
  colours to a reference.
- Rendering per-stain RGB images (the ImageJ / `hed2rgb` look). The viewer can
  tint a float channel later; that is a viewer display concern.
- Viewer UI changes. The viewer already displays `float32` channels with a
  display range; any stain-specific UI is separate work.
- Fluorescence or multichannel (>3 channel) input.

## Anti-goals

- Output that cannot be measured: no 8-bit quantisation, no clamping of
  concentrations (clamping negatives at zero biases a mean measurement).
- Numbers that disagree with the method as defined here. The formula below is
  the single source of truth; tools differ from it in known ways (see
  "Relation to other tools") and are not test oracles.
- Breaking any existing transformation, channel name or Python API.

## Constraints

- Existing transformer contract (`transformationex.hpp`): stateless const
  `applyTransformation`, `computeChannelDataTypes`, `bindToSource` for
  input-dependent setup, `computeColorProfile` for what the next stage receives,
  `getInflationValue` (0 here — purely per-pixel).
- Must stay safe under concurrent reads (`TransformerScene::supportsConcurrentReads`
  forwards the origin's); the bound transformation is immutable.
- Rejections belong at bind time (scene construction), not the first tile read.
- Two repos: the library, then the binding pinned to it.

## Approaches considered

| | Approach | Trade-off |
|---|---|---|
| **A (chosen)** | `float32` stain amounts, one channel per stain | Measurable and analysable as-is; viewer shows it like a fluorescence channel. Looks like an intensity map, not a tinted image. |
| B | Reconstructed per-stain RGB (8-bit) | Familiar look, but amounts are mixed back into colour and rounded — useless for measurement and analysis; 3 channels per stain. |
| C | Both, by mode | Covers everything but doubles API/test/binding surface; B's look can be added later in the viewer on top of A. |

The user picked **A**.

## Design

### The method

For each pixel with channel intensities `I = (R, G, B)` and background
(white-level) intensity `I0`:

1. Optical density per channel: `OD_c = -log10( clamp(I_c, 1, I0) / I0 )`.
   The lower clamp of 1 only avoids `log(0)`.
2. Stain amounts: `C = OD · M⁻¹`, where `M` is the 3×3 matrix whose rows are the
   unit-length OD vectors of the stains (and, for two stains, a third
   complementary vector — below).
3. Output the stain channels of `C` as `float32`, unclamped.

`M⁻¹` is computed once, at bind time.

### Stain matrices

Rows are RGB OD vectors, normalised to unit length at bind time. All presets
are the ImageJ Colour Deconvolution built-ins (Ruifrok & Johnston 2001), so the
three are one consistent set and match the matrices a pathologist sees in
ImageJ. These values are authoritative as written.

| Preset | Stains | Vectors (ImageJ "H&E", "H DAB", "H&E DAB") |
|---|---|---|
| `HE` | Hematoxylin, Eosin | H (0.644211, 0.716556, 0.266844); E (0.092789, 0.954111, 0.283111) |
| `HDAB` | Hematoxylin, DAB | H (0.650, 0.704, 0.286); DAB (0.268, 0.570, 0.776) |
| `HED` | Hematoxylin, Eosin, DAB | H (0.650, 0.704, 0.286); E (0.072, 0.990, 0.105); DAB (0.268, 0.570, 0.776) |
| `Custom` | user-named | 2 or 3 vectors supplied by the caller, each with a name |

Two-stain matrices need a third row to be invertible. It is built the ImageJ
way, so the residual matches ImageJ's third channel: for each component `c`,
`v3[c] = 0` if `v1[c]² + v2[c]² > 1`, else `sqrt(1 − v1[c]² − v2[c]²)`; then
`v3` is normalised. Its amount is the **residual** — the part of the OD the two
stains do not explain.

### Relation to other tools

The matrices match ImageJ; the OD formula is plain base-10 optical density.
Known differences, documented in the user docs and not tested against:

- ImageJ rescales OD to an 8-bit 0–255 display range and offsets intensities
  by one; its numbers are a monotone rescaling of ours, not equal.
- scikit-image `rgb2hed` divides OD by 6 (`log(x)/log(1e-6)`), works on [0, 1]
  input, does not normalise rows, uses its own HED matrix, and in recent
  versions clamps negative amounts to zero.

Validation at bind time: every vector has three finite, non-negative
components and non-zero length; for custom matrices the names are non-empty;
the 3×3 matrix is not singular (condition check); a custom matrix has 2 or 3
vectors.

### Output channels

- One `float32` channel per stain, in matrix order, named after the stain.
- Optional **residual** channel (`setResidual(true)`), named "Residual", appended
  last. Off by default. Only meaningful for two-stain matrices; requesting it
  with a three-stain matrix is rejected at bind time.

So `HE` → 2 channels (3 with residual), `HED` → 3 channels.

### Background intensity `I0`

- Configurable; default **auto** (`setBackground(0)`), resolved at bind time:
  - `uint8` input: 255.
  - `uint16` input: `2^bits − 1`, where `bits` is the origin scene's
    `getChannelSignificantBits` for the three channels, when the input types
    equal the origin's (nothing earlier in the chain changed the type) and
    `bits` is in 9…16 and the same for all three channels; otherwise 65535.
    Most 16-bit brightfield is 10–14-bit, and assuming 65535 for 12-bit data
    would add ~1.2 OD to every pixel.
- `getBackground()` on the unbound wrapper returns what was set (0 = auto); the
  resolved value belongs to the bound transformation and is exposed on the
  filter class for tests.
- An explicit value must be > 0. Pixels brighter than `I0` clamp to OD 0.

### Input requirements (checked in `bindToSource`)

- Exactly 3 channels, all the same type, `uint8` or `uint16`.
- `float32` is rejected: a preceding `ColorManagement` gives LinearRGB, Lab and
  XYZ the same 3 × `float32` signature with an empty profile, so the stage could
  not tell meaningful input from meaningless, and LinearRGB would make the
  presets wrong anyway (next point).
- Anything else (grey, fluorescence, 4-channel) is rejected with a message
  naming the channel count/types.
- Pixel values are used **as encoded**, without linearising sRGB. That is the
  convention of Ruifrok, ImageJ and scikit-image, and the published vectors
  were derived that way; linearising would make the presets wrong. A caller who
  wants colour-managed input chains `ColorManagement` in front (sRGB target to
  normalise scanner colour, keeping the convention). This deliberately departs
  from the ICC spec's note that OD is "computed from linear RGB".

### Colour profile

`computeColorProfile` returns an empty `ColorProfile` — stain amounts are not a
colour space. A following `ColorManagement` is rejected at bind time by its own
channel-count/data-type checks (2–3 `float32` channels), not by the profile. `amendColorProfile` is not overridden
(the scene still reports where its colour came from).

### Channel names — new hook

Today `TransformerScene::getChannelName` forwards the origin's names, so the
stain channels would be labelled with the RGB names. Add to `TransformationEx`:

```cpp
virtual std::vector<std::string> computeChannelNames(
    const std::vector<std::string>& names) const { return names; }
```

`TransformerScene` accumulates names alongside data types in its constructor
(after binding, like `computeChannelDataTypes`) and `getChannelName` returns the
accumulated name. The default is pass-through, so every existing transformation
keeps today's behaviour — including `ColorTransformation(GRAY)`, which keeps
reporting origin channel 0's name.

### API (C++)

Follows the existing pair pattern: a filter class (`StainSeparation`,
`TransformationEx`) and a public wrapper (`StainSeparationWrap`,
`TransformationWrapper`), plus:

- `TransformationType::StainSeparation` (+ `operator<<`).
- Enum `StainPreset { HE, HDAB, HED, Custom }` in its own header.
- Entries in both factory switches (`transformations.cpp`) and
  `transformer.cpp`'s wrapper→filter switch; header added to `wrappers.hpp` and
  `public-headers.cmake`.

Wrapper surface:

```cpp
StainPreset getPreset() const;            void setPreset(StainPreset);
// custom: names and OD vectors, 2 or 3 of each; setting them selects Custom
void setCustomStains(const std::vector<std::string>& names,
                     const std::vector<std::array<double,3>>& vectors);
std::vector<std::string> getStainNames() const;   // resolved, for any preset
std::vector<std::array<double,3>> getStainVectors() const;
bool getResidual() const;                 void setResidual(bool);
double getBackground() const;             void setBackground(double); // 0 = auto
```

### API (Python, slideio-python)

```python
sep = slideio.StainSeparation()            # default preset HE
sep.preset = slideio.StainPreset.HDAB
sep.set_custom_stains(["Hematoxylin", "DAB"], [[0.65, 0.70, 0.29], [0.27, 0.57, 0.78]])
sep.residual = True
sep.background = 0                         # auto
hed = slideio.transform_scene(scene, [sep])
h = hed.read_block(rect, channel_indices=[0])   # float32 stain amounts
```

Plus `StainPreset` and `TransformationType.StainSeparation` enum values.

## Testing

- **Round trip:** synthesise RGB pixels from known stain amounts
  (`I = I0 · 10^-(C·M)`), separate, recover the amounts within tolerance — for
  each preset and a custom matrix; `uint8` and `uint16` input (including a
  12-bit `uint16` origin for auto background).
- **Reference values:** a handful of pixels with amounts computed by hand from
  the formula and the preset matrices, committed as literals; plus the
  two-stain third row checked against ImageJ's complement for `HE`/`HDAB`.
- **Channels:** count, `float32` type and names for each preset, with and
  without residual.
- **Rejections at bind time:** 1-channel, 4-channel, `float32`, mixed types, zero/negative
  vector, singular custom matrix, residual with three stains, bad `I0`.
- **Composition:** `ColorManagement(sRGB)` → `StainSeparation`; and
  `StainSeparation` → `ColorManagement` rejected.
- **Level reads:** reading a zoom level through the transformed scene equals
  separating that level's RGB.
- **Names hook:** existing transformations still report origin names.
- **Python:** a binding test in slideio-python using an existing H&E test slide.

## Left to the builder

- Wrapper state when switching between `Custom` and a preset (e.g. whether
  custom vectors are kept).

- Exact file split, tolerance values in tests, and the singular-matrix
  threshold.
- Vectorised implementation (e.g. per-row `cv::log` + `cv::transform`) vs a
  per-pixel loop — whichever is clean and fast.
- Documentation updates (slideio docs page for transformations, BREAKING_CHANGES
  only if the names hook changes a public signature — it should not).
