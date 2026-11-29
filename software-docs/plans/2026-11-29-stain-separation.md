# Stain Separation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A `StainSeparation` transformation that turns brightfield RGB into named `float32` stain-amount channels (OD units), exposed in C++ and Python.

**Architecture:** A new `TransformationEx` filter + `TransformationWrapper` pair in `src/slideio/transformer`, bound per source in `bindToSource` (resolves background, builds and inverts the 3×3 matrix). A new pass-through `computeChannelNames` hook on `TransformationEx`, accumulated by `TransformerScene`, gives the output channels their stain names. Then a pybind11 binding in the separate `slideio-python` repo.

**Tech Stack:** C++17, OpenCV, GoogleTest, CMake/Conan (`install.py`); pybind11, unittest/pytest.

**Spec:** `software-docs/specs/2026-11-29-stain-separation-design.md` (read it first; it is the source of truth for every value below).

## Global Constraints

- Branch `feat/stain-separation` in `D:\Projects\slideio\slideio` (already created, spec committed). Bindings: branch `feat/stain-separation` in `D:\Projects\slideio\slideio-python`.
- Formula: `OD_c = -log10( clamp(I_c, 1, I0) / I0 )`; `C = OD · M⁻¹`, `M` rows = unit-normalised stain vectors (+ complement row for two stains). Output `float32`, **never clamped**.
- Presets (ImageJ vectors, verbatim): `HE` H (0.644211, 0.716556, 0.266844), E (0.092789, 0.954111, 0.283111); `HDAB` H (0.650, 0.704, 0.286), DAB (0.268, 0.570, 0.776); `HED` H (0.650, 0.704, 0.286), E (0.072, 0.990, 0.105), DAB (0.268, 0.570, 0.776). Names: "Hematoxylin", "Eosin", "DAB"; residual "Residual". Default preset `HE`, residual off, background 0 (= auto).
- Complement row (two stains): per component `v3[c] = 0` if `v1[c]² + v2[c]² > 1` else `sqrt(1 − v1[c]² − v2[c]²)`, on the normalised v1, v2; then normalise v3.
- Input: exactly 3 channels, all `DT_Byte` or all `DT_UInt16`. Everything else, including `DT_Float32`, rejected in `bindToSource`.
- Auto background: `DT_Byte` → 255; `DT_UInt16` → `2^bits − 1` when the input types equal the origin scene's channel types, all three `getChannelSignificantBits` are equal and in 9…16; otherwise 65535.
- All validation errors raised at bind time (scene construction) via `RAISE_RUNTIME_ERROR`, never from `applyTransformation`.
- `getInflationValue()` = 0; `computeColorProfile` returns `ColorProfile()`; `amendColorProfile` not overridden.
- Existing transformations' channel names, types and behaviour unchanged.
- Build: `py install.py -a build-only -c release` from the repo root (`python`/`python3` are Store stubs on this machine — use `py`). Tests: `build/bin/Release/slideio_transformer_tests.exe`. Never run two test suites at the same time.
- Commits on the feature branch only; no push, no PR until the user asks.

## Review Focus

1. **Pure white / background pixels** (I = I0, and I > I0 for an explicit lower I0) → all stain amounts exactly 0, no NaN. Owned by Task 2 (`StainSeparation.whiteIsZero`).
2. **Black pixels** (I = 0) → finite amounts (clamp to 1), no `inf`/NaN. Task 2 (`StainSeparation.blackIsFinite`).
3. **Reading a subset of channels** (`componentIndices = {0}` — hematoxylin only, the viewer's case) returns the hematoxylin values, not channel 0 of RGB. Task 3 (`StainSeparationScene.readsSingleStainChannel`).
4. **Zoom-level reads** give the same numbers as separating that level's RGB (viewer and processor read levels). Task 3 (`StainSeparationScene.levelReadMatchesSeparatedLevel`).
5. **One configured wrapper reused across two scenes** with different input depth (8-bit and 12-bit-in-16) resolves background per scene, not last-bind-wins. Task 2 (`StainSeparation.bindingIsPerSource`).

---

### Task 1: Channel-name hook on transformations

**Files:**
- Modify: `src/slideio/transformer/transformationex.hpp` (new virtual), `src/slideio/transformer/transformerscene.hpp/.cpp` (accumulate names; `getChannelName` returns them)
- Test: `src/tests/transformer/test_channelnames.cpp` (new; add to `src/tests/transformer/CMakeLists.txt` `TEST_SOURCES`)

**Interfaces:**
- Produces: `virtual std::vector<std::string> TransformationEx::computeChannelNames(const std::vector<std::string>& names) const` — default returns `names`. `TransformerScene` gains `std::vector<std::string> m_channelNames`, seeded from `originScene->getChannelName(i)` and updated in the constructor loop right after `computeChannelDataTypes`, using the bound transformation. `getChannelName(channel)` returns `m_channelNames[channel]`.

- [ ] **Step 1: Write the failing tests** (use a `TestScene` with 3 channels, `DT_Byte`, and `setChannelAttribute`/names as the testlib allows; build `TransformerScene` directly)
  - `ChannelNames.passThroughKeepsOriginNames`: `GaussianBlurFilter` → names equal origin's three names.
  - `ChannelNames.grayKeepsOriginChannelZeroName`: `ColorTransformation(GRAY)` → 1 channel, name == origin channel 0's name.
  - `ChannelNames.overridingTransformationRenames`: a test-local `TransformationEx` subclass returning `{"A","B"}` and two `DT_Float32` types → `getChannelName(0)=="A"`, `(1)=="B"`.
  - `ChannelNames.chainAccumulates`: renaming transformation followed by `GaussianBlurFilter` → still `"A","B"`.
- [ ] **Step 2: Build and run** `slideio_transformer_tests.exe --gtest_filter=ChannelNames.*` — expect the override tests to FAIL (names come from origin).
- [ ] **Step 3: Implement** the hook and accumulation as in Interfaces.
- [ ] **Step 4: Run** `--gtest_filter=ChannelNames.*` → PASS; then the full `slideio_transformer_tests.exe` → all PASS.
- [ ] **Step 5: Commit** `feat(transformer): transformations can rename their output channels`

### Task 2: `StainSeparation` filter

**Files:**
- Create: `src/slideio/transformer/stainpreset.hpp` (`enum class StainPreset { HE, HDAB, HED, Custom };`), `src/slideio/transformer/stainseparation.hpp/.cpp`
- Modify: `transformationtype.hpp` (append `StainSeparation` after `ColorManagement`), `transformationtype.cpp` (`operator<<` → `"StainSeparation"`), `src/slideio/transformer/CMakeLists.txt` (sources)
- Test: `src/tests/transformer/test_stainseparation.cpp` (new; add to test CMakeLists)

**Interfaces:**
- Consumes: `computeChannelNames` (Task 1).
- Produces (class `StainSeparation : public TransformationEx`, type `TransformationType::StainSeparation`; copyable like `ColorTransformation`):
  - `StainPreset getPreset() const; void setPreset(StainPreset)`
  - `void setCustomStains(const std::vector<std::string>& names, const std::vector<std::array<double,3>>& vectors)` — sets preset to `Custom`; size mismatch or size ∉ {2,3} throws immediately.
  - `std::vector<std::string> getStainNames() const; std::vector<std::array<double,3>> getStainVectors() const` — the preset's (or custom) as configured, un-normalised.
  - `bool getResidual() const; void setResidual(bool)`
  - `double getBackground() const; void setBackground(double)` — 0 = auto; negative throws immediately.
  - `double getResolvedBackground() const` — meaningful on a bound copy (0 on an unbound one).
  - `cv::Matx33d getMatrix() const` — the bound, row-normalised `M` (with complement row); zero matrix when unbound.
  - Overrides: `bindToSource` (returns a new bound `StainSeparation` holding resolved `I0` and `cv::Matx33d` inverse), `computeChannelDataTypes` (n × `DT_Float32`, n = stains + residual), `computeChannelNames`, `computeColorProfile` (→ `ColorProfile()`), `applyTransformation`.
- Test fixture: a test-local `CVScene` subclass (`MatScene`) that serves a fixed `cv::Mat` (`CV_8UC3` or `CV_16UC3`) for any rect via `cv::resize` to the requested size, with configurable significant bits; tests build `TransformerScene` over it and read with `readResampledBlockChannelsEx`.

- [ ] **Step 1: Write the failing tests**
  - `StainSeparation.defaults`: preset `HE`, residual false, background 0, names `{"Hematoxylin","Eosin"}`.
  - `StainSeparation.channelsPerPreset`: `HE`→2, `HE`+residual→3 (last name "Residual"), `HDAB`→`{"Hematoxylin","DAB"}`, `HED`→3; all `DT_Float32`.
  - `StainSeparation.roundTrip<Preset>` for HE, HDAB, HED and a custom 2-stain matrix, `uint8` and `uint16` (bits 16): synthesise `I = round(I0 · 10^-(C·M))` for amounts like `C = (0.5, 0.2[, 0.3])`, separate, `EXPECT_NEAR` per stain within 0.02 (uint8) / 0.001 (uint16).
  - `StainSeparation.complementRowMatchesImageJ`: bound HE third row ≈ (0.6360, 0.0, 0.7717) within 1e-3 (expose the bound matrix to tests through a `getMatrix()` accessor returning `cv::Matx33d`).
  - `StainSeparation.whiteIsZero`, `StainSeparation.blackIsFinite` (Review Focus 1–2), with explicit background 200 and a pixel at 230 → 0.
  - `StainSeparation.negativeAmountsAreNotClamped`: a pixel off the stain plane (e.g. pure green-ish OD) yields some amount < 0.
  - `StainSeparation.autoBackground`: `uint8`→255; `uint16` bits 12×3 → 4095; bits mixed (12,12,14) → 65535; bits 0 → 65535; explicit 1000 → 1000.
  - `StainSeparation.bindingIsPerSource` (Review Focus 5): one configured object bound to an 8-bit and a 12-bit `MatScene` → 255 and 4095; the unbound object still reports background 0.
  - `StainSeparation.rejectsAtBind` (each `EXPECT_THROW` on `TransformerScene` construction): 1 channel; 4 channels; `DT_Float32`; mixed types; zero vector; vector with a negative component; NaN component; empty custom name; singular custom matrix (two parallel vectors); residual with `HED`; residual with a 3-vector custom.
  - `StainSeparation.colorProfileIsEmpty`: `computeColorProfile(anything).isEmpty()`.
- [ ] **Step 2: Build and run** `--gtest_filter=StainSeparation.*` → FAIL (does not compile / missing class).
- [ ] **Step 3: Implement.** Bind: validate types/channels, normalise rows, add complement row for two stains, reject if `|det(M)| < 1e-6`, invert with `cv::invert(..., DECOMP_SVD)` or `Matx33d::inv()`, resolve `I0`. Apply: convert block to `CV_32FC3`, clamp to [1, I0], OD via `cv::log` ÷ `−ln 10` with `I0` folded in, `cv::transform` with the inverse (transposed for OpenCV's row-vector convention — the round-trip tests catch a mistake here), then keep the first n output channels (stains, plus residual = third channel when requested).
- [ ] **Step 4: Run** `--gtest_filter=StainSeparation.*` → PASS; full `slideio_transformer_tests.exe` → PASS.
- [ ] **Step 5: Commit** `feat(transformer): StainSeparation colour-deconvolution filter`

### Task 3: Public wrapper, factory wiring, scene-level tests

**Files:**
- Create: `src/slideio/transformer/stainseparationwrap.hpp/.cpp`
- Modify: `transformations.cpp` (both switches: `makeTransformationCopy` and the wrapper-copy switch), `transformer.cpp` (`transformFromWrapper`), `wrappers.hpp`, `public-headers.cmake` (add `stainpreset.hpp`, `stainseparationwrap.hpp`), `src/slideio/transformer/CMakeLists.txt`
- Test: `src/tests/transformer/test_stainseparation.cpp` (append `StainSeparationScene.*`)

**Interfaces:**
- Consumes: Task 2's `StainSeparation` API.
- Produces: `class SLIDEIO_TRANSFORMER_EXPORTS StainSeparationWrap : public TransformationWrapper` mirroring `ColorTransformationWrap` (holds `std::shared_ptr<StainSeparation> m_filter`), forwarding `getPreset/setPreset`, `setCustomStains`, `getStainNames`, `getStainVectors`, `getResidual/setResidual`, `getBackground/setBackground`, `getType`, `getFilter()`. Header comment documents the OD formula and the "Relation to other tools" differences from the spec (this is the user-facing doc of record; the Python docstring in Task 4 links the same points).

- [ ] **Step 1: Write the failing tests** (open `TestTools::getTestImagePath("svs", "CMU-1-Small-Region.svs")` with `SLIDEIO_SKIP_IF_IMAGE_MISSING`; use `transformScene(scene, wrap)`)
  - `StainSeparationScene.namesAndTypesThroughPublicApi`: HE → 2 channels, names "Hematoxylin"/"Eosin", `DT_Float32`.
  - `StainSeparationScene.readsSingleStainChannel` (Review Focus 3): read a 256×256 block with channel `{0}` and with all channels; channel-0 values identical.
  - `StainSeparationScene.levelReadMatchesSeparatedLevel` (Review Focus 4): via the internal `CVScene` (as `test_levels.cpp` does), level-1 read of the transformed scene equals `StainSeparation` applied to the origin's level-1 read, `EXPECT_NEAR` 1e-5 per pixel.
  - `StainSeparationScene.colorManagedInputWorks`: `[ColorManagement(sRGB), StainSeparation]` via `transformSceneEx` builds and reads.
  - `StainSeparationScene.colorManagementAfterIsRejected`: `[StainSeparation, ColorManagement]` throws at construction.
  - `StainSeparationScene.copyKeepsConfiguration`: copying via `makeTransformationCopy` keeps preset HDAB, residual, background.
- [ ] **Step 2: Build and run** `--gtest_filter=StainSeparationScene.*` → FAIL.
- [ ] **Step 3: Implement** the wrapper and the switch entries.
- [ ] **Step 4: Run** full `slideio_transformer_tests.exe` → PASS; then `./run-tests.sh release` once (alone) → all binaries PASS (catches the public-headers check).
- [ ] **Step 5: Commit** `feat(transformer): public StainSeparation wrapper and wiring`

### Task 4: Python binding (`slideio-python`)

**Files:**
- Modify: `D:\Projects\slideio\slideio-python\src\pybind.cpp` (enum value, `StainPreset` enum, `StainSeparation` class), `slideio/core/__init__.py`, `slideio/__init__.py` (re-exports + `__all__`), `tests/test_public_api.py` (new names)
- Create: `tests/test_stain.py`

**Interfaces:**
- Consumes: `StainSeparationWrap` (Task 3), built library install at `D:\Projects\slideio\slideio\build\install` (`py install.py -a install -c release` in the library repo first).
- Produces (Python): `TransformationType.StainSeparation`; `StainPreset` with values `HE`, `HDAB`, `HED`, `CUSTOM` (upper-case, like `ColorTarget`); class `StainSeparation(TransformationWrapper)` with read-only `type`, properties `preset`, `residual`, `background`, read-only `stain_names`, `stain_vectors`, and method `set_custom_stains(names: list[str], vectors: list[sequence of 3 floats])`. Docstring states units (OD), no clamping, and the ImageJ/scikit-image differences.

- [ ] **Step 1: Create branch** `feat/stain-separation` in slideio-python.
- [ ] **Step 2: Write the failing tests** in `tests/test_stain.py` (pattern of `test_color.py`, image `get_test_image_path("svs", "CMU-1-Small-Region.svs")`):
  - `test_defaults`: preset `HE`, residual False, background 0, `stain_names == ["Hematoxylin", "Eosin"]`.
  - `test_transform_returns_named_float32_channels`: `transform_scene(scene, [sep])` → `num_channels == 2`, `get_channel_name(0) == "Hematoxylin"`, `read_block((0,0,64,64))` dtype `float32`, shape `(64,64,2)`, all finite.
  - `test_custom_stains`: `set_custom_stains(["H","D"], [[0.65,0.70,0.29],[0.27,0.57,0.78]])` → preset `CUSTOM`, names `["H","D"]`.
  - `test_bad_input_raises`: `set_custom_stains(["H"], [[1,0,0]])` raises; `HED` + residual raises `RuntimeError` on `transform_scene`.
  - Add the new names to `test_public_api.py`'s expected export list.
- [ ] **Step 3: Build** with `SLIDEIO_INSTALL_DIR=D:/Projects/slideio/slideio/build/install` (`py setup.py build_ext --inplace` or the repo's documented dev build), run `pytest tests/test_stain.py tests/test_public_api.py` with `SLIDEIO_IMAGES_PATH` set → FAIL before Step 4.
- [ ] **Step 4: Implement** the binding and re-exports.
- [ ] **Step 5: Run** `pytest tests/test_stain.py tests/test_public_api.py tests/test_color.py` → PASS.
- [ ] **Step 6: Commit** `feat: StainSeparation transformation binding`. The `extern/slideio` submodule bump to the merged library commit happens after the library PR merges — not in this task.
