# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

SlideIO is a C++ library (with Python bindings in a separate repo) for reading medical/microscopy slide images. It supports 16 formats (SVS, AFI, SCN, CZI, ZVI, NDPI, VSI, DCM, QPTIFF, OME-TIFF, PHTIFF, MRXS, BIF, LIF, ND2, GDAL) through a pluggable driver architecture. Cross-platform: Linux, macOS, Windows.

The 16 formats are served by 15 driver libraries: PHTIFF (Philips TIFF) has no library of its own — it ships inside the `slideio-svs` library, as `PHTIFFImageDriver`/`PHTIFFSlide`/`PHTIFFTiledScene` (`phtiff*.cpp` in `src/slideio/drivers/svs/`). `PHTIFFTiledScene` derives from `SVSTiledScene` to reuse the tiled-tiff reading path; everything format specific (detection, metadata parsing in `phtdescription.cpp`/`phtmetadata.cpp`, level-to-directory matching, tile padding crop) lives in the PHTIFF classes. Both driver ids are declared in `svsdriverids.hpp`.

## Build Commands

Prerequisites: Conan v2+, CMake 3.15+, C++17 compiler, Python 3.6+.

```bash
# Full build (conan + configure + build), release only:
python3 install.py -a install -c release

# Individual steps:
python3 install.py -a conan              # Install dependencies via Conan
python3 install.py -a configure-only     # CMake configure only
python3 install.py -a build-only         # Build only (after configure)
python3 install.py -a clean --clean      # Clean build directories

# Build specific config:
python3 install.py -a build -c debug     # Debug build
python3 install.py -a build -c release   # Release build
python3 install.py -a build -c all       # Both (default)

# Custom build/install directories:
python3 install.py -a install -bd /path/to/build -pr /path/to/install
```

```bash
# Build the binary distribution packages for the current platform:
python3 install.py -a package -c release       # conan + configure + build + package
python3 install.py -a package-only -c release  # package an already-built tree
```

Packages land in `build/packages`. Release only -- `package` refuses a debug
configuration, because a distribution of `_d`-suffixed libraries with a SONAME
matching nothing serves nobody. What comes out depends on the platform: a `.zip`
plus a separate `-pdb.zip` on Windows, a `.tar.gz` on macOS, and on Linux either
`libslideio<major>.<minor>` + `libslideio-dev` `.deb` files or a `.tar.gz`.

Every artifact also carries the two command line tools, installed as
`slideio-converter` and `slideio-tiffinspector`. They are **renamed at install
time**, not built under those names -- the build tree keeps `converter` and
`tiffinspector` -- because `converter` is far too generic a name to put in a
shared `/usr/bin`. On Debian they are a third package, `slideio-tools`, rather
than part of the runtime: they install to unversioned paths, so shipping them
from `libslideio<major>.<minor>` would make two minor releases claim
`/usr/bin/slideio-converter` and defeat the co-installability the versioned
SONAME exists for.

The tools carry their own `INSTALL_RPATH` of `$ORIGIN;$ORIGIN/../lib`
(`@executable_path` on macOS) because they live in `bin/` while the libraries
live in `lib/`. Both entries are load-bearing: the first keeps the build tree
working, where everything sits together, and the second is the installed layout.
Inside the `.deb` this is invisible -- `/usr/lib` is a trusted loader directory --
so the archives are the only place it is tested, and the release smoke steps run
both tools out of the unpacked package on every platform for exactly that reason.

Which of the two Linux shapes is not a preference: `packaging.cmake` looks for
`dpkg` and picks DEB where it exists, TGZ where it does not. A Debian or Ubuntu
machine gets packages; an RPM-based one -- the manylinux_2_28 image among them --
gets the archive, instead of CPack failing on a missing tool. Override with
`-DSLIDEIO_LINUX_PACKAGE_FORMAT=DEB` or `TGZ`. `install.py` reads the chosen
generator back out of `CPackConfig.cmake` rather than deciding again, so the two
cannot disagree.

**manylinux builds run in a container, not on the host.** Both workflows drive
`docker run -v` over `booritas/slideio-manylinux_2_28_x86_64:2.10.0` rather than
using it as a job `container:`: a container job must host the runner's Node, and
this image exists to be old -- glibc 2.28 is the point of it. The tag is pinned
because `latest` on that repository is two years behind the versioned tags, so
the pin has to be moved by hand whenever the image is rebuilt. Note that the
image's conan cache is a snapshot: a dependency added to the tree since the image
was built (lcms, for one) compiles from source inside the job.

The archive is named from `SLIDEIO_PLATFORM_TAG`, which the release job sets to
`manylinux_2_28-x86_64` through the environment -- `CMakeLists.txt` reads it from
there as well as from `-D`, because `install.py` owns the cmake command line.
Without it the artifact would be called `linux-x86_64` and say nothing about the
glibc floor that is the reason to download it.

`.github/workflows/release.yml` runs exactly these commands on a `v*` tag and
attaches the results to a draft GitHub Release; `workflow_dispatch` does
everything except publish, which makes it a real rehearsal. A manual run takes
two inputs -- `platforms` (`all`, `windows`, `debian` or `macos`) so checking
one platform costs one job instead of three, and `skip_tests` for iterating on
packaging itself. Neither can reach a release page: the publish job is gated on
the event being a tag **push**, and a tag push carries no inputs. Both halves of
that condition matter -- the dispatch API accepts a tag as a ref, so a manual run
can report `ref_type == 'tag'` too. Note that GitHub offers
the Run workflow button only for workflow files present on the **default
branch**, so the workflow cannot be dispatched from a feature branch until it
is merged. Before publishing,
each platform runs the corpus-free unit suites and then builds
`auxfiles/package-smoke/` against the package it just produced -- a standalone
`find_package(slideio)` consumer that knows nothing about the build tree. That
smoke test is the only thing that catches a header missing from the `-dev`
package or a driver left out of an archive.

Three statements of the version have to agree and are checked mechanically:
`projectVersion` in `CMakeLists.txt`, `SLIDEIO_VERSION` in
`src/slideio/slideio/slideio_def.hpp` (configure fails if they differ), and the
git tag (the workflow fails if it differs). Bumping a version means editing both
files.

See `software-docs/specs/2026-09-13-ci-library-distribution-design.md`.
Two traps recorded there, because both fail silently: **do not give the macOS
libraries a `VERSION`/`SOVERSION`** -- it renames the dylibs, `FIX_MACOS_RPATH`
matches install names against the literal strings in `NAME_TOOL_LIB_LIST`, and
the rewrite quietly becomes a no-op -- and **do not switch the CMake package
config to `install(EXPORT)`** while the modules link their dependencies through
the plain `target_link_libraries(tgt a b c)` signature, which would drag every
conan imported target into the exported interface.

Build output: `build/release/bin/` and `build/debug/bin/` on Linux/macOS; `build/` on Windows.

## Running Tests

Tests use Google Test. Test executables (release build):

```bash
./build/release/bin/slideio_tests              # Main test suite
./build/release/bin/slideio_converter_tests    # Converter tests
./build/release/bin/slideio_transformer_tests  # Transformer tests
./build/release/bin/slideio_ndpi_tests         # NDPI driver tests
./build/release/bin/slideio_vsi_tests          # VSI driver tests
./build/release/bin/slideio_pke_tests          # PKE driver tests
./build/release/bin/slideio_ometiff_tests      # OME-TIFF tests
./build/release/bin/slideio_phtiff_tests       # Philips TIFF (PHTIFF) tests
./build/release/bin/slideio_mrxs_tests         # MIRAX (MRXS) tests
./build/release/bin/slideio_bif_tests          # Ventana BIF tests
./build/release/bin/slideio_lif_tests          # Leica LIF tests
./build/release/bin/slideio_nd2_tests          # Nikon ND2 tests

# Run a single test:
./build/release/bin/slideio_tests --gtest_filter="TestSuiteName.TestName"

# Run all tests matching a pattern:
./build/release/bin/slideio_tests --gtest_filter="*SVS*"
```

There are also single tests for memory/perf in `src/single_tests/`.

### Test images

Tests read from three roots, named by `SLIDEIO_TEST_DATA_PATH`,
`SLIDEIO_TEST_DATA_PRIV_PATH` and `SLIDEIO_IMAGES_PATH`. The corpus under the last
one is far larger than most machines hold, so it tends to be rotated in and out.

Set `SLIDEIO_SKIP_MISSING_IMAGES=1` and a test whose image is absent **skips**
instead of failing, naming the file it wanted. Leave it unset -- as CI must -- and a
missing image fails exactly as before, so coverage cannot quietly disappear. This
matters for reading a run at all: without it a rotated-out directory turns a suite
entirely red and a real regression is indistinguishable from an absent file.

`software-docs/TEST_IMAGES.md` lists every image the tests name, with its size and
how many tests would be lost by deleting it. Regenerate it with
`python3 auxfiles/list-test-images.py`.

The MRXS driver is the one exception to "test images live outside the repository":
its synthetic bundles are committed in `src/tests/mrxs/data/` (about 230 KB, written by
`auxfiles/mrxs-fixtures/generate.py`, which shares no code with the driver), so the
parser and renderer tests need no corpus. `.gitattributes` marks that directory
`-text`: the fixtures are exact bytes, CRLF included on purpose, and autocrlf would
silently change what they test. Every `slideio_mrxs_tests` suite that does need the
corpus is named `MRXSCorpus*`, and CI runs the executable with
`--gtest_filter=-MRXSCorpus*` -- a corpus test with any other name breaks CI. The
OpenSlide references those corpus suites compare against, and the per-region JPEG
decoder difference they allow for, are produced by hand with the tools listed in
`auxfiles/mrxs-fixtures/README.md`.

The BIF driver has no committed fixtures: every `slideio_bif_tests` suite that needs the
corpus is named `BIFCorpus*`, and CI runs it with `--gtest_filter=-BIFCorpus*`.

`GDALTiffPyramid.*` is in the corpus-free `slideio_tests` filter that CI runs
(`build-validation.yml`, `release.yml`), so every test in that suite must write its
own fixtures -- they are generated at run time by `src/tests/main/gdaltiffwriter.cpp`
-- and a corpus-dependent test given that suite name breaks CI. `TiffTools.*` is in
that filter too: the plain `TEST(TiffTools, ...)` suite writes its TIFFs with libtiff
at run time, while the corpus-reading `TiffToolsTests` fixture suite stays out of CI.
`ImageDriverManagerInit.*` is in it as well, deliberately including the
ThreadSanitizer run: its one test re-executes the binary as a death-test child so
that the first touch of `ImageDriverManager` in a process comes from many threads
at once, which is the only place the `call_once` guard on `initialize()` can be
observed. It opens no file; keep the suite corpus-free.

The OME-TIFF and NDPI suites follow the same positive-filter pattern, since most of
their suites read the corpus. CI runs `slideio_ometiff_tests` with
`--gtest_filter=OMETiffDriver.*:OTToolsTests.*:OTDimensionsTest.*` -- the
`OMETiffDriver` suite writes its own OME-TIFFs with libtiff, the other two are pure
unit tests, and a corpus test belongs in `OMETiffDriverCorpus` or `OTImageDriverTests`
-- and `slideio_ndpi_tests` with `--gtest_filter=NDPITiffTools.*`, whose tests write
their TIFFs with the NDPI libtiff fork at run time. A corpus-dependent test given one
of these suite names breaks CI.

The LIF driver is the MRXS arrangement again: its synthetic files are committed in
`src/tests/lif/data/` (written by `auxfiles/lif-fixtures/generate.py`), `.gitattributes`
marks that directory `-text` because the fixtures are exact bytes, every
`slideio_lif_tests` suite that needs the corpus is named `LIFCorpus*`, and CI runs the
executable with `--gtest_filter=-LIFCorpus*` -- a corpus test with any other name breaks CI.

The ND2 driver is the same arrangement a third time: its synthetic files are committed in
`src/tests/nd2/data/` (25 of them, written by `auxfiles/nd2-fixtures/generate.py`),
`.gitattributes` marks that directory `-text` because the fixtures are exact bytes, every
`slideio_nd2_tests` suite that needs the corpus is named `ND2Corpus*`, and CI runs the
executable with `--gtest_filter=-ND2Corpus*` -- a corpus test with any other name breaks CI.
The legacy JPEG 2000 fixtures need `imagecodecs` to regenerate; the generator is
otherwise standard-library only.

## Architecture

### Module Hierarchy (each is a shared library, prefixed `slideio-`):

- **core** — Bottom layer. Fundamental types (Rect, Size, Range, Resolution, enums, exceptions, the logging seam) and the abstract base classes: `CVScene` (raster image), `CVSlide` (slide container), `ImageDriver`, `LevelInfo` (zoom pyramid)
- **imagetools** — Image I/O utilities: TIFF handling, JPEG2000 codec, FreeImage wrapper, color processing, tile management
- **slideio** (main) — Public API: `Slide`, `Scene`, `ImageDriverManager` (loads drivers dynamically)
- **converter** — Format conversion (mainly TIFF output), multithreaded encoding
- **transformer** — Image filters and color transformations (Gaussian, Canny, Sobel, etc.)
- **drivers** — 15 format-specific shared libraries, each implementing `ImageDriver`/`CVScene`/`CVSlide` (the svs library serves both SVS and PHTIFF)

### Driver Plugin Pattern

Each driver in `src/slideio/drivers/<format>/` is an independent shared library that:
1. Subclasses `ImageDriver` (registration/detection)
2. Subclasses `CVSlide` (file-level metadata, scene enumeration)
3. Subclasses `CVScene` (raster data access, zoom pyramid navigation)

### Key Design Patterns

- **Zoom pyramid support**: Slides contain multi-resolution levels accessed via `LevelInfo`
- **Multidimensional images**: 2D, 3D (Z-slices), and 4D (time-series) via CVScene
- **Block-based reading**: Efficient region extraction with arbitrary scaling
- **Level-addressed reading**: `CVScene::readResampledLevelBlockChannelsEx` reads a rect given in the coordinates of a named zoom level, bypassing level selection. Pyramid drivers override it; the base class has a working default. Public API: `Scene::readResampledLevelBlockChannels` / `readResampledLevel4DBlockChannels`, exposed to Python as `read_block_from_level`. A `TransformerScene` exposes its origin's pyramid unchanged and reads the origin at the level it was asked for. The rule that settles what a transformation means at a level: **its parameters are in the pixels of the level being read**, so a blur radius covers the same number of pixels at every level and therefore more tissue at coarser ones. That is not a new decision — `computeInflatedRectParams` divides the inflation by the requested scale, so a scaled-down read has always applied the kernel at the output resolution, and a level read agrees with the equivalent scaled read bit for bit
- **Concurrency contract**: `CVScene::supportsConcurrentReads()` says whether
  two block reads of one scene may overlap. It defaults to `false`, and the
  base class serialises reads for any scene that does not override it, so a new
  driver is safe by construction. A driver overrides it only once every mutable
  object on its read path is either cursor-free (`FileReader`) or per-thread
  (`ContextPool`, which hands out `ReadContext` subclasses one borrower at a
  time). Use `ContextPool` for per-thread read state rather than inventing a
  second mechanism, and never `thread_local` for anything holding a file
  handle — that ties a descriptor's lifetime to a thread rather than to the
  `Scene` that owns it, which on Windows shows up as a file the user cannot
  delete after closing the slide. (Three `thread_local`s on these paths hold no
  file state and are therefore fine: `FileReader` keeps one event object on the
  Windows read path, pole's `PositionalFile` keeps a manual-reset event of its
  own mirroring it, and `tempfile.cpp` keeps two for random names.) Concurrent
  today: SVS, PHTIFF, AFI, PKE, SCN, NDPI, CZI, VSI, OME-TIFF, ZVI, MRXS, BIF, LIF, ND2, GDAL. A
  `TransformerScene` forwards its origin scene's `supportsConcurrentReads()`
  rather than hard-coding `false`, so wrapping one of these in a transform no
  longer silently downgrades it to serialised reads. A scene that wraps another
  forwards `readSerialisationMutex()` too, so the whole wrap chain serialises on
  the origin's one mutex; a wrapper that kept its own would exclude neither a
  second wrapper over that origin nor a direct read of it. The two forwards are
  a pair — `lockIfSerialised()` reads the *wrapper's* `supportsConcurrentReads()`,
  so a wrapper that forwarded only the mutex and reported `true` over a
  non-concurrent origin would take no lock at all and reopen the hazard. Also
  read the origin through its `…Ex` variants only — the public entry points
  would re-enter the non-recursive mutex and deadlock — and keep the origin
  alive for the wrapper's lifetime.
- **Open options**: `openSlide(path, driver, options)` takes `<driver-id>.<name>` -> string keys. `ImageDriverManager` rejects a key with no prefix or an unknown driver before touching the file, then hands the chosen driver its own keys with the prefix stripped through `ImageDriver::openFile(path, options)`; the base implementation rejects any key, so a driver without options needs nothing. A driver that honours options overrides that *and* `CVScene::getOpenOptions()` (full prefixed keys): the converter re-opens a scene per reader thread with `openSlide(path, driver, scene->getOpenOptions())`, and without the second override the re-open yields a different raster and silently falls back to one shared scene. Helpers (`splitOptionKey`, `optionKeyOf`, `parseBoolOption`) are in `slideio/core/openoptions.hpp`. `slideio-converter` passes them as `-o key=value` (repeatable, one per occurrence); its parser lives in `src/tools/converter/sceneconverter.cpp`, which `slideio_converter_tests` compiles in, since nothing else links the tool's sources. The one option today is `mrxs.crop_to_content`, default **true**: the MRXS scene is the content box (OpenSlide's bounds, clipped), as QuPath shows it. MRXS tests that describe the nominal canvas open with `false`. See `software-docs/specs/2026-11-15-open-slide-options-design.md`
- **Tiled area downscale**: `slideio/core/tools/tiledareadownscale.hpp` (moved out of LIF) is the shared bounded-memory downscale that LIF and ND2 use for reads far below native size. It is bit-exact with `cv::resize(INTER_AREA)` whenever a source row fits in the budget -- on x86. On arm64 a non-integer ratio may differ by 1 (`fullWidthTileTolerance`): clang fuses `a += b * c` into one rounding there and OpenCV's area resize is fused only in its scalar loops, not its NEON pass, so no reimplementation can track it without copying OpenCV's lane boundaries. Integer ratios stay exact everywhere
- **Library naming**: `slideio-<module>` with `_d` suffix for debug builds

### Source Layout

```
src/
├── slideio/
│   ├── core/           # slideio-core
│   ├── slideio/        # slideio (main API)
│   ├── imagetools/     # slideio-imagetools
│   ├── converter/      # slideio-converter
│   ├── transformer/    # slideio-transformer
│   └── drivers/        # 15 driver libraries, serving 16 formats
│       ├── svs/  afi/  scn/  czi/  zvi/     # svs/ also serves PHTIFF
│       ├── ndpi/ vsi/  dcm/  pke/
│       └── ome-tiff/  gdal/  mrxs/  bif/  lif/  nd2/
├── tests/              # Test suites (one per module/driver)
├── single_tests/       # Memory leak and performance tests
└── tools/              # CLI tools
```

## Public headers

40 headers ship in the `-dev` package. Each module names its own in
`src/slideio/<module>/public-headers.cmake`, next to the headers themselves, and
those five lists are the single definition of the public surface: the root
`CMakeLists.txt` turns them into the `install(FILES)` rules, and
`src/public_headers_check/` compiles every one of them the way a consumer would.
Making a header public is a one-line change in the module that owns it.

The check builds one translation unit per public header, each including its
header twice -- once to prove the header is self-contained, the second time to
prove its include guard works. Two things make that directory different from
every other one, and **both are load-bearing**:

- its include path is the staged tree in `build/public-include` and nothing
  else, so an include of an internal header cannot resolve;
- `SLIDEIO_INTERNAL_HEADER` is not defined for it.

Remove either and the check still passes -- vacuously, and forever. That is not
a hypothetical: with the include-path reset removed, a public header including
`slideio/core/refcounter.hpp` compiles clean, because the header is then found
in `src/` instead of the staged tree.

`SLIDEIO_INTERNAL_HEADER` is the project's real public/internal seam, set by
`add_compile_definitions` in the root `CMakeLists.txt` for the whole in-tree
build and by nothing a consumer compiles. `rect.hpp`, `size.hpp` and `range.hpp`
include their `.inl` only under it; those `.inl` files hold the
`cv::Rect`/`cv::Size`/`cv::Range` conversions and pull
`<opencv2/core/types.hpp>`, while the `.hpp` forward-declares the cv types
itself so the declarations still compile without OpenCV. **The `.inl` files must
never be installed** -- doing so would make OpenCV a public dependency. The same
reasoning keeps `cvscene.hpp`, `cvslide.hpp` and `imagedriver.hpp` internal,
which is why the "OpenCV Interface" that `slideio.hpp`'s Doxygen mainpage
advertises has no shipped headers.

What the check cannot prove is that a header is self-contained on a *different*
standard library. It compiles with one toolchain, so a header that reaches
`std::tuple` or `std::shared_ptr` only because this implementation's `<memory>`
or `<string>` happens to pull it in still passes. Four public headers were in
exactly that state and now include what they use; when adding one, include the
standard headers for every `std::` name it mentions rather than trusting a green
local build.

Headers are staged with `configure_file(... COPYONLY)` rather than `file(COPY)`
precisely because of the trap documented below for `extern/pole`: `configure_file`
registers its input as a configure dependency, so editing a public header
re-runs cmake and re-stages it.

`core/resolution.hpp` is public but reached by no other public header -- `Scene`
returns resolutions as `std::tuple<double,double>`. It stays because it has
shipped in every release; removing it needs a `BREAKING_CHANGES.md` entry.

## Documentation

- The public site www.slideio.com -- user documentation, Python and C++ API reference, release announcements -- lives in the separate repository `Booritas/slideio-doc` and is published by Read the Docs. It pins this repository as the submodule `extern/slideio` for the C++ headers and the version; a release means a news post there and a submodule bump.
- `software-docs/` holds internal engineering documentation: `specs/` (designs), `plans/` (implementation plans), `TECH_DEBT.md`, `BREAKING_CHANGES.md`, `review.md`. Internal docs go here; nothing in this repository is published.
- Record exported-API changes that break out-of-tree callers in `software-docs/BREAKING_CHANGES.md`, grouped by branch.
- `CHANGELOG.md` at the root lists notable changes per release, starting with 2.11.0. It summarises the breaking changes and links to `BREAKING_CHANGES.md` for the detail rather than repeating it.

## Dependencies (managed via Conan)

spdlog, SQLite3, OpenCV, ZLIB, tinyxml2, ICU, libtiff, libjpeg, WebP, OpenJPEG, Iconv, nlohmann_json, lcms

Every one of them resolves from **conan center**. There is no private remote and
no conan-center-index fork to bootstrap: nothing has to be `conan create`d
before a build, `conan install -b missing` is all a fresh machine needs, and a
CI job or container needs no credentials. Anything that could not come from
conan center is a git submodule under `extern/` instead -- see below. Keep it
that way: a new dependency belongs on conan center, in `extern/`, or nowhere.

The JPEG XR codec is *not* a Conan package. It is the `extern/jpegxrcodec` git
submodule (github.com/Booritas/jpegxrcodec, pinned at v1.0.3), added to the build
with `add_subdirectory` from the root `CMakeLists.txt`. It builds a static
`jxrcodec` target that slideio-imagetools, slideio-czi and slideio-ndpi link
against; there is no `find_package(jpegxrcodec)` any more. A clone without
`--recurse-submodules` needs `git submodule update --init` before configuring, or
CMake stops with a FATAL_ERROR naming the empty directory. Plain `--init` is
enough: jpegxrcodec's own googletest submodule is only needed for its tests,
which the slideio build forces off.

pole, the OLE compound-file reader the zvi driver reads ZVI storages with, is
the same arrangement: the `extern/pole` submodule (github.com/Booritas/pole,
pinned just past v1.0.4) in place of `pole/1.0.4@slideio/stable`, added from the root
`CMakeLists.txt` because it needs nothing but the standard library. It builds a
static `pole` target that slideio-zvi and the main test suite link directly --
no `find_package(pole)`, no `pole::pole`. It spells its tests option
`PACKAGE_TESTS`, the same name jpegxrcodec uses, so the one cache entry the
root sets turns both off.

pole publishes no include directory of its own, and everything that consumes it
says `<pole/...>` while its headers sit in `includes/`. The root `CMakeLists.txt`
stages that prefix in the build tree -- `file(COPY)` of `includes/` into
`${CMAKE_BINARY_DIR}/extern/pole/include/pole` -- which is the layout the Conan
recipe produced by copying the same directory into the package as
`include/pole`. It also redirects the `pole` target's archive output: pole sets
`CMAKE_ARCHIVE_OUTPUT_DIRECTORY` to `${CMAKE_BINARY_DIR}/install/lib`, which in
this build tree is the directory `install.py` installs into.

**That `file(COPY)` (`CMakeLists.txt:231`) runs at configure time.** A header
edited inside `extern/pole` is *not* picked up by a plain rebuild: the build
compiles the stale copy already staged in the build tree, silently and without
a warning. Re-run CMake configure after touching anything in
`extern/pole/includes/`.

pole also carries a positional read path now, which is what lets ZVI report
concurrent reads: `StorageIO` reads through a `PositionalFile` doing `ReadFile`
with an `OVERLAPPED` offset on Windows and `pread` elsewhere, and
`ole::basic_stream::read_at`/`size` expose it upward. That is
`slideio::FileReader::readAt` and its retry loop reimplemented, deliberately,
because pole must stay standard-library-only -- it cannot depend on
slideio-core, and a shared primitive would invert the dependency. A fix to the
retry loop or the Windows open flags belongs in both, and both class comments
say so and name the other. pole's write path still shares one `std::fstream`
and stays serialised.
`StreamImpl::read` walks runs of consecutively numbered blocks and issues one
positional read per run rather than one per block, so a sequentially written
stream costs a single read — `ole::basic_stream::read_calls()` reports the
count, and pole's own suite asserts on it. That fix removed the single-threaded
read regression the positional path originally carried; do not reintroduce a
per-block loop.
See `software-docs/specs/2026-09-09-zvi-concurrent-reads-design.md` and
`software-docs/TECH_DEBT.md` §19-§21.

The NDPI driver's two forks are also submodules rather than Conan packages:
`extern/ndpi-libjpeg-turbo` (github.com/Booritas/ndpi-libjpeg-turbo, v2.1.2) and
`extern/ndpi-tiff` (github.com/Booritas/ndpi-tiff, v4.3.0), replacing the
`ndpi-libjpeg-turbo/2.1.2@slideio/stable` and `ndpi-libtiff/4.3.0@slideio/stable`
packages. Unlike jpegxrcodec they are added from
`src/slideio/drivers/ndpi/CMakeLists.txt`, not the root: ndpi-tiff needs zlib,
libdeflate, xz_utils, zstd and libwebp, which are on `CMAKE_PREFIX_PATH`
only inside the directory where that driver's Conan files are generated, and the
ndpi driver is their only consumer.

The two have to move together. libtiff calls libjpeg, the driver calls it too
(`ndpitifftools.cpp` includes `jpeglib.h`), and the fork is built `WITH_JPEG8`
and `WITH_MEM_SRCDST` -- both change the size of `jpeg_decompress_struct`. Two
libjpeg builds that disagree show up at runtime as "JPEG parameter struct
mismatch", not as a link error. One in-tree build removes the whole class of
problem, and with it the `-b ndpi-libtiff/*` force-build `install.py` used to
need.

ndpi-tiff is a pristine submodule, so the `ndpi-libtiff` recipe's
`4.3.0-0001-cmake-dependencies.patch` cannot be applied to it. Shim find modules
in `cmake-scripts/ndpi-tiff-deps/` do the same job from outside, publishing the
imported-target names libtiff links (`Deflate::Deflate`, `ZSTD::ZSTD`,
`WebP::WebP`) from the ones Conan actually provides, and resolving
`find_package(JPEG)` to the in-tree `jpeg-static`. They are deliberately not
`GLOBAL`: the vsi, ome-tiff and phtiff modules have their own `JPEG::JPEG` from
the regular libjpeg.

Two things about that arrangement are easy to break. The ndpi-tiff subdirectory
sets `CMAKE_FIND_PACKAGE_PREFER_CONFIG OFF`, because the Conan toolchain turns
it on and config mode would match `zstd-config.cmake` for `find_package(ZSTD)`
on a case-insensitive filesystem -- reporting success while creating
`zstd::libzstd_static` instead of the `ZSTD::ZSTD` libtiff links. And the shims
are handed their include directories explicitly, derived from
`<pkg>_PACKAGE_FOLDER_<CONFIG>`: for libdeflate and zstd, Conan's
`<pkg>_INCLUDE_DIRS_<CONFIG>` arrives empty in this graph even though the
libraries and link interface are intact, so relying on it silently loses the
headers and libtiff fails on `libdeflate.h`.

**No build links jbig-kit, deliberately.** JBIG is libtiff's bilevel (1-bit)
codec; slideio's TIFF reader rejects anything but 8/16/32/64 bits per sample,
so a JBIG-compressed directory was never readable, and jbig-kit is GPL-2.0,
which must not be statically linked into a shipped library or wheel. Every
profile under `conan/` sets `libtiff/*:jbig=False` (conan center's libtiff 4.6.0
recipe defaults it to True; 4.7.x default to False), and the ndpi driver builds
its libtiff fork with `jbig OFF` and `CMAKE_DISABLE_FIND_PACKAGE_JBIG`. The
`Compression::JBIG*` enum values are tag names for metadata and stay. A new
profile must carry the option; a libtiff bump that drops the option silently
reintroduces the library.

spdlog is a static library linked `PRIVATE` into `slideio-core` alone. That is a
link-time-singleton constraint, not an ordinary dependency: the logging
threshold and sink must exist in exactly one shared library.

lcms (`lcms/2.16`, the Little-CMS colour engine) is likewise linked `PRIVATE`,
into `slideio-imagetools` alone, and `<lcms2.h>` is included from exactly one
translation unit: `src/slideio/imagetools/icctransform.cpp`. Everything above it
-- the drivers, `slideio-transformer`'s `ColorManagement`, the public headers --
sees only slideio's own colour vocabulary in `slideio/core/colorprofile.hpp`, so
no consumer of an installed header needs lcms2 on its include path.

Conan profiles are in `conan/<Platform>/` with variants per distro/arch.

## Build System Notes

- `install.py` auto-detects platform, architecture, and Linux distro to select the correct Conan profile
- CMake toolchain file: `./cmake/conan_toolchain.cmake` (generated by Conan)
- Windows uses Visual Studio 17 2022 generator; Linux/macOS use Unix Makefiles
- On CentOS/manylinux: adds `-D_GLIBCXX_USE_CXX11_ABI=0`
- Docker builds for manylinux wheels: see `docker/` directory and `docker-build-linux.sh`
