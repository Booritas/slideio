# Changelog

Notable changes to the SlideIO C++ library. Exported-API changes that break
out-of-tree callers are described in full in
[software-docs/BREAKING_CHANGES.md](software-docs/BREAKING_CHANGES.md); the entries
marked **Breaking** below summarise them.

## [Unreleased]

### Added

- **Transformer**: `StainSeparation`, a colour-deconvolution transformation
  that turns a brightfield RGB scene into per-stain amounts. Presets HE, HDAB and
  HED use the ImageJ Colour Deconvolution vectors; a custom two- or three-stain
  matrix can be supplied with `setCustomStains`. A two-stain matrix can add an
  ImageJ-style residual channel. The output is float32 optical-density units,
  not clamped. The background intensity is automatic by default: 255 for 8-bit
  data and, for 16-bit data, `2^bits - 1` from the scene's significant bits
  (65535 when they are unknown or mixed); an explicit value overrides it.
  Transformed scenes now report transformation-defined channel names (for
  example the stain names); the names of GRAY and Canny output are unchanged.
- **GDAL**: pyramid support for generic TIFFs. A TIFF whose SubIFDs or
  reduced-resolution pages form a pyramid (COG, libvips, bfconvert) opens as one
  scene with zoom levels, and a downscaled read is served from the matching
  level instead of the full-resolution page. **Breaking**: such a file reports
  fewer scenes, and mask pages are no longer scenes; see
  [BREAKING_CHANGES.md](software-docs/BREAKING_CHANGES.md).
- **GDAL**: concurrent reads. GDAL scenes, TIFF and FreeImage alike, report
  `supportsConcurrentReads()`, so two block reads of one scene no longer
  serialise -- except whole-level decodes of striped TIFF levels, which still
  run one at a time per file to bound memory. The handles a TIFF reads through
  come from one pool per file, bounded whatever the page count.

### Changed

- **Build**: jbig-kit is no longer linked. It reached every slideio library two
  ways: conan center's libtiff 4.6.0 recipe enables its `jbig` option by
  default, and the NDPI driver's in-tree libtiff fork was configured with the
  codec on. Both are now off (`libtiff/*:jbig=False` in every conan profile,
  `jbig OFF` for the fork). Nothing is lost: JBIG is a bilevel (1-bit) codec
  and slideio's TIFF reader accepts only 8/16/32/64 bits per sample, so no
  JBIG-compressed directory was ever decodable; a file carrying the tag still
  opens and still reports `Compression::JBIG`. jbig-kit is GPL-2.0, so this
  also removes a copyleft component from the shipped binaries and wheels.
  Expect libtiff to rebuild from source once per machine: the option changes
  its conan package id.

### Fixed

- **ImageDriverManager**: the driver table was populated under an emptiness
  check, not a lock, so two threads whose first call into the library overlapped
  -- `openSlide`, `getDriverIDs` or `findDriver` -- could both populate it at
  once and corrupt the heap. Initialisation is now `call_once`-guarded. Python
  callers were shielded by the GIL until `open_slide` started releasing it
  around the native open.
- **OME-TIFF**: `PhysicalSizeX` and `PhysicalSizeY` without a unit attribute
  were ignored, and the scene used the TIFF directory resolution. They now use
  the schema default, the micrometre, as the Z resolution already does. The
  micrometre is also recognised when spelt with the Greek small letter mu
  (U+03BC) instead of the micro sign (U+00B5), as some Python writers do.
- **OME-TIFF**: a `PhysicalSize` unit that cannot be read -- a typo, an empty
  string, `pixel` or `reference frame` -- returned the number as metres. The
  scene now falls back to the TIFF directory resolution instead, and the
  conversion reports 0 (unknown) for such a unit.
- **OME-TIFF**: the length-unit table had the large SI prefixes inverted (`Mm`,
  `Gm`, `Tm`, `Pm`, `Em` read as their small counterparts), `dam` and `hm` too
  small, `Ym` and `Zm` taken for the yocto- and zeptometre (now `ym` and `zm`),
  and no `li` (line). All are fixed.
- **TIFF**: a `ResolutionUnit` of 1 (no absolute unit) gave the raw
  `XResolution` as metres per pixel. The resolution is now 0 (unknown). A file
  that omits the `ResolutionUnit` tag is read as dots per inch, which TIFF 6.0
  defines as the default; it used to give the raw value too. This changes every
  reader that takes the directory resolution: the GDAL and PKE drivers, and
  the OME-TIFF fallback when `PhysicalSize` is absent.
- **NDPI**: the driver's own copy of the directory scan had the same fall-through
  for `ResolutionUnit` 1 and an absent tag, and converted an inch-unit
  resolution with the centimetre factor. Both are fixed as for TIFF above.
- **TIFF**: a directory without `SamplesPerPixel` is read as one channel, the
  TIFF default, instead of zero.

## [2.11.1] - 2026-11-22

### Fixed

- **OME-TIFF**: a tiled pyramid level that fits in a single tile smaller than the
  tile size was stretched to the level size, interpolating its pixels. The tile
  is now cropped to the level, so reads return the pixels the file holds
  ([#102](https://github.com/Booritas/slideio/pull/102)).

## [2.11.0] - 2026-11-14

### Added

- **Four new drivers**, each detected automatically, each reporting concurrent reads:
  - **MRXS** (3DHISTECH MIRAX): stitched rendering from camera positions, scene
    metadata and associated images, decoded-image and file-handle caches, bounded
    resampling of large regions. A bare `Slidedat.ini` path opens too. The scene
    is cropped to the bounding box of the scanned area by default, as QuPath shows
    it; the open option `mrxs.crop_to_content=false` gives the full canvas OpenSlide
    reports, and `mrxs.crop` metadata gives the box's offset on that canvas.
  - **BIF** (Roche Ventana): one scene per area of interest, per-boundary stitching
    geometry, stitched level reads with per-tile decode, iScan and EncodeInfo XML
    metadata.
  - **LIF** (Leica): container header, XML and memory-block index, stride-based
    layout, plane timestamps, magnification, and a `Color` channel attribute derived
    from single-hue LUT names.
  - **ND2** (Nikon NIS-Elements): chunked files (Ver2.x and Ver3.x) and legacy
    JPEG 2000 files, including 9- to 15-bit codestreams; experiment loops, plane
    timestamps, T fitted to the frames present, magnification from the objective
    name, and recovery of a file whose chunk map trailer is missing.
- **Computed scenes**: `makeScene` builds a `Scene` from a caller-implemented
  `ISceneSource` and a `SceneMetadata` declaration, validated at construction. A
  source with a real pyramid serves level reads directly, and such a scene can be
  converted like any other. New public headers `slideio/slideio/scenesource.hpp`
  and `slideio/slideio/scenemetadata.hpp`.
- **Open options**: `openSlide(path, driver, options)` passes driver-namespaced
  options (`<driver-id>.<name>` -> value) to the driver that opens the file. Keys
  for other drivers are ignored; a key without a driver prefix, an unknown driver
  or an option name the driver does not know is rejected, the first two before the
  file is touched. The two-argument `openSlide` is unchanged. Converting a scene
  re-opens it with the options it was opened with. `mrxs.crop_to_content` is the
  first option. `slideio-converter` takes them as `-o key=value`, repeatable; for
  example, `-o mrxs.crop_to_content=false` converts the full MRXS canvas.
- `slideio/core/channelattributes.hpp` names the standard channel attributes
  (`ChannelAttribute::Color`, `Name`, `EmissionWavelength`, `ExcitationWavelength`);
  the drivers and the converter use them instead of literal keys.
- `CVScene::getChannelBackground(channel)`: the per-channel value of pixels a scene
  has no data for. The default keeps the previous rule (255 for byte channels, 0
  otherwise).
- A shared bounded-memory area downscale for reads far below native size, used by
  LIF and ND2. It matches `cv::resize(INTER_AREA)` bit for bit when a source row
  fits in the budget on x86; on arm64 a non-integer ratio may differ by 1.
- JPEG 2000 *striped* TIFF directories are decoded, not only tiled ones (for
  example a VSI "FocusMap").
- In-memory JPEG, PNG and BMP stream decoding in `slideio-imagetools`, and reading
  of the `XMLPacket` and `ImageDepth` TIFF tags.

### Changed

- **Breaking:** the scenes of a multi-file VSI slide are ordered by stack id, then
  path, rather than by file-system listing order, so the order is the same on every
  platform. A scene may sit at a different index than before; select scenes by
  `Scene::getName()` where it matters.
- VSI volumes whose metadata names no C dimension infer it from their tiles, and ETS
  files are paired with volumes by stack id (#50).
- NDPI files share one striped-raster cache budget across all open files, and
  concurrent reads of an NDPI scene no longer serialise on its decode.
- Scenes of the NDPI, CZI and GDAL drivers stay readable after their slide is
  released.

### Fixed

- **Breaking:** a block read of channels with different data types raises
  `slideio::RuntimeError` instead of returning a block typed by the first channel
  (#90).
- **Breaking:** a negative block size raises `slideio::RuntimeError` from every read
  path, before any allocation (#88).
- **Breaking:** an invalid scene index raises `slideio::RuntimeError` from every
  driver, and a negative index no longer reads out of bounds (#87).
- **Breaking:** `Transformation` has a virtual destructor, and a `Transformation`
  subclass defined outside SlideIO is rejected instead of being misread (#89). Code
  compiled against an earlier `transformation.hpp` must be rebuilt.
- **Breaking:** converting channels of mixed data types to OME-TIFF raises
  `slideio::RuntimeError` instead of writing a file that contradicts its own OME-XML.
- A block read whose rectangle crosses the scene edge fills the overhang with
  background in every driver (#45). GDAL, single-frame DCM, striped SVS, PKE and VSI
  scenes used to fail with an OpenCV assertion, and small scenes stretched the
  clipped part over the whole block.
- The converter no longer writes the untransformed pixels of a transformed scene: a
  transform is shared across reader threads instead of being re-opened by path.
- Indexed (palette) images decoded through FreeImage are expanded.
- `scaleRect` computes the far edge in 64-bit, avoiding overflow on very large
  slides.
- ND2: `getPlaneTimestamp` returns 0 for an out-of-range index (#98).

### Build and packaging

- The macOS release package is built on the `macos-26` runner (still with a
  macOS 12 deployment target); `macos-14` is retired.
- The release job also runs the `TiledAreaDownscale` unit tests on every platform.

[2.11.1]: https://github.com/Booritas/slideio/compare/v2.11.0...v2.11.1
[2.11.0]: https://github.com/Booritas/slideio/compare/v2.10.0...v2.11.0
