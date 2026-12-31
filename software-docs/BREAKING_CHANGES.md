# Breaking Changes

There is no changelog in this repository yet; this file is a short, factual
record of exported-API changes that break out-of-tree callers, so a consumer
upgrading past a given branch/commit knows what to check. Entries are grouped
by branch.

---

## feature/gdal-pyramidal-tiff

### A pyramidal TIFF opens in the GDAL driver as fewer scenes

**Module:** `slideio-gdal`
**Files:** `src/slideio/drivers/gdal/gdalslide.cpp`, `gdaltiffscene.cpp`,
`gdaltiffgrouping.cpp`

A TIFF the GDAL driver opens used to yield one scene per top-level directory,
each with a single zoom level, and its SubIFDs were never seen. Its directories
are now grouped: a full-resolution page becomes one scene, and its SubIFDs and
the reduced-resolution pages (`SubfileType` bit 0) that follow it become that
scene's zoom levels when they match its channels, data type and aspect ratio.
A file with SubIFDs or reduced-resolution pages -- a COG, or a pyramid written by
libvips or bfconvert -- therefore reports fewer scenes, and scene indices past
the first pyramid shift. Transparency-mask pages (`SubfileType` bit 2) are no
longer scenes at all, unless the file holds nothing but masks. A TIFF with
neither SubIFDs, reduced pages nor masks opens exactly as before. The grouping
rules are in `software-docs/specs/2026-11-27-gdal-pyramidal-tiff-design.md`.

### `GDALSlide::getRawMetadata` returns the scene's metadata for a file that collapsed to one scene

**Module:** `slideio-gdal`
**Files:** `src/slideio/drivers/gdal/gdalslide.cpp`

A slide with exactly one scene reports that scene's metadata as its own, in JSON;
a slide with more reports none (`MetadataFormat::None`). That rule is unchanged,
but the grouping above changes which side of it a file lands on: a TIFF of two or
more pages that now opens as a single pyramid scene used to return an empty
string from `GDALSlide::getRawMetadata`, and now returns the base directory's
metadata, with `getMetadataFormat()` reporting `JSON` instead of `None`.

### A GDAL-opened TIFF is no longer held open between `openSlide` and the first read

**Module:** `slideio-gdal`
**Files:** `src/slideio/drivers/gdal/gdalslide.cpp`, `gdaltiffscene.cpp`

The slide used to keep the file's handle open from `openSlide` until the slide
was destroyed. It now scans the file, closes it, and opens handles only when a
read needs one, from a pool shared by the file's scenes that keeps them until the
last scene is gone. Two consequences: on Linux, once the file has been unlinked,
a read that has to open a new handle -- the first read, or one that grows the
pool under concurrency -- fails, where it used to succeed through the handle
opened at `openSlide`; on Windows, the file can be deleted or replaced while the slide is
open and before its first read, and that read then sees the new file.

---

## fix/issue-90-mixed-channel-types

### A block read of channels of mixed data types raises `slideio::RuntimeError`

**Module:** `slideio-core`, reached through every `Scene`/`CVScene` block read
(`readBlock*`, `readResampled*`, `read4D*`, `readResampledLevel*`) and every driver
**Files:** `src/slideio/core/cvscene.cpp` (`CVScene::blockDataType` and the
public read entry points), `src/slideio/slideio/scene.cpp` (buffer overloads)

A read whose channels differ in data type -- `{0: Byte, 3: Float32}`, say --
used to succeed and return a block typed by the first channel alone, so the
other channels were written at the wrong width (#90). It now raises
`slideio::RuntimeError` on every driver, as computed scenes already did. That
includes a read naming no channels on a scene whose channels differ: it used
to return a corrupted block and now throws. Read such a scene one data type
per call. Python surfaces the error as `RuntimeError`.

---

## fix/issue-88-negative-block-size

### A negative block size raises `slideio::RuntimeError` from every read

**Module:** `slideio-core`, reached through every `Scene`/`CVScene` resampled,
4D and level block read, and the transformer
**Files:** `src/slideio/core/cvscene.cpp` (`CVScene::validateBlockSize`, the
public read entry points, `initializeSceneBlock`), `src/slideio/slideio/scene.cpp`
(buffer overloads)

A block size with a negative width or height used to fail in one of three ways,
depending on the path: OpenCV's `cv::Exception` from a `cv::Mat` allocation, a
misleading `RuntimeError` "Supplied memory buffer is too small" from `Scene`'s
buffer reads, or -- with both dimensions negative through a buffer read -- no
error at all (#88). Every read now raises `slideio::RuntimeError` naming the size
before any allocation. A C++ caller that caught `cv::Exception` for this must
catch `slideio::RuntimeError` or `std::exception`. A zero-size block is still a
no-op. Python surfaces the error as `RuntimeError`.

---

## fix/issue-89-transformation-downcast

### `Transformation` has a virtual destructor; outside subclasses are rejected

**Module:** `slideio-transformer` (exported: `Transformation`,
`makeTransformationCopy`, `transformScene`, `transformSceneEx`)
**Files:** `src/slideio/transformer/transformation.hpp`,
`transformations.cpp`, `transformer.cpp`, `checkedcast.hpp`

`Transformation` gains `virtual ~Transformation()`, so deleting a subclass through
a `Transformation*` is no longer undefined. That adds a slot to its vtable and to
every subclass's: code compiled against an earlier `transformation.hpp` must be
rebuilt, the Python bindings included.

`makeTransformationCopy` (both overloads) and `transformScene` used to downcast to
whichever built-in class `getType()` named, without checking. A subclass of
`Transformation` or `TransformationWrapper` defined outside SlideIO that reported
a built-in type was read as that class -- undefined behaviour, observed as an
access violation (#89). They now raise `slideio::RuntimeError`. Such subclasses
were never supported; the built-in wrappers remain the way to build a
transformation from outside the library.

---

## fix/issue-87-negative-scene-index

### An invalid scene index raises `slideio::RuntimeError` from every driver

**Module:** OME-TIFF, QPTIFF (PKE), SCN and ZVI drivers, reached through
`Slide::getScene(index)`
**Files:** `src/slideio/drivers/ome-tiff/otslide.cpp`, `pke/pkeslide.cpp`,
`scn/scnslide.cpp`, `zvi/zvislide.cpp` (`getScene`)

These four drivers threw `std::runtime_error` for a scene index past the end.
They now raise `slideio::RuntimeError`, as the other drivers always have, and
every driver also rejects a negative index, which used to read out of bounds
(#87). `slideio::RuntimeError` derives from `std::exception`, not
`std::runtime_error`, so a C++ caller catching `std::runtime_error` around
`getScene` no longer catches it; catch `std::exception` or
`slideio::RuntimeError`. Python is unaffected: both surface as `RuntimeError`.

---

## feature/scene-source

### OME-TIFF conversion rejects a channel range of mixed data types

**Module:** `slideio-converter` (exported: `converter::convertScene`)
**Files:** `src/slideio/converter/tiffconverter.cpp` (`TiffConverter::checkOMETIFFRequirements`)

Converting channels of different data types -- an 8-bit and a 16-bit channel,
say -- to OME-TIFF used to succeed and produce a file that contradicted
itself: the OME-XML `Pixels` element declared every channel with one type
while each directory held its own channel's samples, so any OME reader,
slideio's included, decoded the other channels as garbage. It now raises
`slideio::RuntimeError` before anything is written, as SVS conversion always
has. A caller converting such a scene should convert each type's channels
separately through `ConverterParameters::setChannelRange`.

---

## issue-45-edge-reads

### Scenes of a multi-file VSI slide can come in a different order

**Module:** VSI driver (`slideio-vsi`), reached through `Slide::getScene(index)`
**Files:** `src/slideio/drivers/vsi/vsifile.cpp` (`VSIFile::readExternalFiles`)

A VSI slide with external `.ets` files numbers its scenes in the order those
files are processed, and they were processed in the order the file system listed
them -- which is not specified, and differs between file systems, so the same
slide could already number its scenes differently on macOS, Linux and Windows.
The list is now sorted by the number of each file's `stack<id>` directory, then by
path, before it is processed, so the order is the same everywhere. Bio-Formats sorts
the same directories as text, so the two agree -- scene `i` is Bio-Formats/QuPath
series `i` -- except on a slide whose stack numbers differ in length, where slideio
puts `stack9999` before `stack10002` and Bio-Formats does not.

The cost is that a caller that read a scene by index on one platform may find a
different scene at that index. In the corpus, `G1M16_ABD_HE_B6.vsi` on macOS
used to list `40x_02` before `40x_01` and now lists `40x_01` first. Which ETS
file belongs to which volume did not change for any corpus file. Code that
needs one particular region should select it by `Scene::getName()`, which has
always been stable.

---

## public-header-separation

### `Scene`'s CVScene constructor and `getCVScene()` moved to `SceneInternal`

**Module:** `slideio` (exported: `Scene`)
**Files:** `src/slideio/slideio/scene.hpp`/`.cpp`,
`src/slideio/slideio/sceneinternal.hpp` (new), and the call sites in
`slideio-converter`, `slideio-transformer` and `slideio-converter`'s CLI tool

Two members are no longer part of `Scene`'s public interface:

```cpp
Scene(std::shared_ptr<CVScene> scene);      // now private
std::shared_ptr<CVScene> getCVScene();      // now on SceneInternal
```

Both are reached through the new internal header
`slideio/slideio/sceneinternal.hpp`, which is **not** installed:

```cpp
slideio::SceneInternal::createScene(cvScene);   // was: new Scene(cvScene)
slideio::SceneInternal::getCVScene(scene);      // was: scene->getCVScene()
```

`Scene` declares `friend struct SceneInternal;` alongside the `friend class
Slide;` it already had.

As with `ConverterParameters::updateNotDefinedParameters`, no out-of-tree caller
could have used either: `CVScene` is defined in `cvscene.hpp`, which has never
shipped, so the constructor could not be called and the `shared_ptr` returned by
`getCVScene()` could only be copied and destroyed, never dereferenced. The
Python bindings, the one real out-of-tree consumer, use neither.

The forward declaration `class CVScene;` stays in `scene.hpp`: `Scene` holds a
`std::shared_ptr<CVScene>` member, so the name has to be visible there. What
changed is that it is now confined to the private section instead of appearing
in the signatures of public members.

### `ConverterParameters::updateNotDefinedParameters` replaced by a free function

**Module:** `slideio-converter` (exported: `ConverterParameters`)
**Files:** `src/slideio/converter/converterparameters.hpp`/`.cpp`,
`src/slideio/converter/converterparametersinternal.hpp` (new),
`src/slideio/converter/tiffconverter.cpp`

The public member

```cpp
void ConverterParameters::updateNotDefinedParameters(const std::shared_ptr<CVScene>& scene);
```

is gone. The same work is now done by

```cpp
namespace slideio::converter {
    void updateNotDefinedParameters(ConverterParameters& parameters,
                                    const std::shared_ptr<CVScene>& scene);
}
```

declared in the new internal header `slideio/converter/converterparametersinternal.hpp`,
which is **not** installed.

No out-of-tree caller could have been calling the member in the first place:
`CVScene` is an internal type whose header `cvscene.hpp` has never shipped, so
the parameter could not be named from outside the build tree. What the member
did accomplish was to put an internal type in the signature of a public class
and force every consumer of `converterparameters.hpp` to read a forward
declaration of a class they were never given -- and to leave the public surface
looking as though the OpenCV-based interface were reachable. Both are now gone:
the forward declaration `class CVScene;` has been removed from the public header
as well.

Behaviour is unchanged. The function needed no privileged access to
`ConverterParameters` -- everything it touches goes through the public
accessors -- so it is a plain free function rather than a friend.

---

## vsi-contract-alignment

### `EtsFileScene` and `vsi::Volume` brought into line with the other drivers

**Module:** `slideio-vsi` (exported: `VSITools`, `vsi::Volume`, `EtsFileScene`)
**Files:** `src/slideio/drivers/vsi/vsitools.hpp`/`.cpp`,
`src/slideio/drivers/vsi/volume.cpp`,
`src/slideio/drivers/vsi/etsfilescene.cpp`

VSI was the first driver to implement this feature and the last to be held to
the rules the later ones settled on. A consistency review across all thirteen
scene classes found it differing in three ways, all now closed. `VSITools`
gained the static `significantBits()`.

**A plane time that precedes the volume's creation time is rebased, and the
acquisition time is dropped.** `cvscene.hpp` requires that the origin never
postdate the earliest plane, so a timestamp is never negative. `CZIScene`,
`DCMScene` and `OTScene` all check that and drop the acquisition time when it
fails; `ZVIScene` derives its origin from the planes, so the two agree by
construction. VSI did neither: `Volume::setPlaneTimestamps` stored the file's
`TIME_VALUE` list unit-scaled and never compared it with the `CREATION_TIME`
the volume reports as its acquisition time. It now does, in
`setPlaneTimestamps`, which is where both values are in hand.

**A stated bit depth wider than the sample reports 0.** VSI was the last reader
of a stated depth without the guard added to SVS, DCM and PHTIFF -- the "Camera
Actual Bit Depth" tag is the camera's, so a volume written narrower than the
camera would have reported more significant bits than a sample holds.

**Any stated depth the sample can hold is accepted, not just 8, 12 or 16.** The
list that replaced was a defensive filter against the recursive tag search that
finds the depth, with no test behind it, and it rejected 10 and 14 -- ordinary
camera depths, and 10 is exactly what the aperio fluorescence files state. The
storage-width check is the better guard and is the one every other driver uses.

---

## gdal-acquisition-time

### `GDALScene` reports the page's acquisition time

**Module:** `slideio-gdal` (exported: `GDALScene`), `slideio-imagetools`
(`SmallImagePage`, `SmallTiffWrapper`, `FIWrapper`)
**Files:** `src/slideio/drivers/gdal/gdalscene.hpp`/`.cpp`,
`src/slideio/imagetools/smallimage.hpp`,
`src/slideio/imagetools/smalltiffwrapper.hpp`/`.cpp`,
`src/slideio/imagetools/fiwrapper.hpp`/`.cpp`

`GDALScene` now overrides `getAcquisitionTime()`. The driver's name is
historical -- it is backed by libtiff for tiff files and FreeImage for
everything else -- so the value comes through a new
`SmallImagePage::getAcquisitionDateTime()` virtual that each wrapper answers
from its own source, as raw `"YYYY:MM:DD HH:MM:SS"` text that
`Tools::parseTiffDateTime` converts. `SmallImagePage` gained a virtual with a
default, so an out-of-tree implementation of it still compiles.

**The tiff page reads TIFFTAG_DATETIME (306), which TIFF defines as the time of
image creation.** No tiff in the gdal corpus carries one, so the test writes a
tiff that does.

**The FreeImage page reads exif DateTimeOriginal (0x9003) and nothing else.**
That is the tag exif defines as when the original image data was generated. It
deliberately does not read DateTime (0x0132), which exif defines as the *file
change* date -- FreeImage's own description of it reads "File change date and
time". Two corpus files show why that matters:

- `colors.png` carries a png `tIME` chunk, which is the image's last
  modification by the png spec's own wording, and FreeImage publishes it under
  the `DateTime` key. Reading that key would have the scene report 2023-05-27
  for a file whose acquisition time is unknown, and re-saving the file would
  move it.
- `Airbus_Pleiades_50cm_8bit_RGB_Yogyakarta.jpg` carries `DateTime`
  2015:02:05 16:27:58 and no `DateTimeOriginal`, so it reports 0 as well.

No corpus file states `DateTimeOriginal`, so the FreeImage half of this is
carried by the tiff test and the rule rather than by a file. Note that the same
tag number means different things in the two standards: TIFF 306 is creation,
exif 0x0132 is file change, which is why one is read and the other is not.

**Neither `getChannelSignificantBits()` nor `getPlaneTimestamp()` is
implemented.** No format this driver opens states how many of the stored bits
carry data: BitsPerSample and the png bit depth are the storage width
`getChannelDataType()` already reports, and no corpus png carries the `sBIT`
chunk that would say otherwise. One page is one plane, so a per-plane timestamp
has nothing to distinguish.

---

## phtiff-acquisition-time

### `PHTIFFTiledScene` reports the scan time and significant bits

**Module:** `slideio-svs` (exported: `PHTMetadata`, `PHTImageDeclaration`,
`SVSScene`), `slideio-core` (`Tools`), `slideio-dcm` (`DCMFile`)
**Files:** `src/slideio/drivers/svs/phtmetadata.hpp`/`.cpp`,
`src/slideio/drivers/svs/phtdescription.hpp`,
`src/slideio/drivers/svs/phtiffscene.cpp`,
`src/slideio/drivers/svs/phtiffslide.hpp`/`.cpp`,
`src/slideio/drivers/svs/svsscene.hpp`,
`src/slideio/core/tools/tools.hpp`/`.cpp`,
`src/slideio/drivers/dcm/dcmfile.cpp`

A philips tiff scene now reports `getAcquisitionTime()` from
`DICOM_ACQUISITION_DATETIME` and `getChannelSignificantBits()` from
`DICOM_BITS_STORED`, both read by `readPHTMetadata`. `PHTMetadata` gained
`acquisitionTime` and `PHTImageDeclaration` gained `significantBits`, so
out-of-tree code embedding either must be rebuilt; `SVSScene` gained
`setSignificantBits()`; `PHTIFFSlide::createAuxScenes` takes the metadata as a
third argument.

**The acquisition time is a root attribute and the significant bits are per
image.** `DICOM_ACQUISITION_DATETIME` sits on the `DPUfsImport` root, so the
label and the macro report the same scan time as the whole slide image.
Philips-1, -2 and -3 state no acquisition time at all and report 0; Philips-4
states `20160718122300.000000`.

`DICOM_BITS_STORED` sits on each `DPScannedImage`, so every scene takes its own
-- but **no auxiliary image in the corpus declares one**: the `LABELIMAGE` and
`MACROIMAGE` objects carry no pixel format attributes at all, so the label and
the macro report 0 and only the whole slide image reports 8. Matching a scene to
its declaration needs the two spellings bridged: `PIM_DP_IMAGE_TYPE` says
`MACROIMAGE` where the auxiliary image is named `Macro`, and comparing those as
they stand is an equality that is never true.

**Not `DICOM_DATE_OF_LAST_CALIBRATION`.** That attribute, with
`DICOM_TIME_OF_LAST_CALIBRATION`, sits beside the acquisition time on the same
root element and is the scanner's calibration: in `Philips-4.tiff` it reads
2016-07-18 12:18:28, four and a half minutes before the 12:23:00 scan. Near
enough to look right in a test that only checked the shape of the value.

**Every corpus file states `DICOM_BITS_STORED` 8 against `DICOM_BITS_ALLOCATED`
8**, so the value matches the storage width there. It is still read from the
file rather than inferred: the format states it, which is the condition
`CVScene::getChannelSignificantBits()` documents for overriding at all.

**A stated depth wider than the sample reports 0, not itself.** `DCMFile` and
`readPHTMetadata` refuse a BitsStored greater than the BitsAllocated beside it,
with a warning, as `SVSTools::significantBitsFromDescription` does for Aperio's
`Acquisition Bit Depth`. BitsStored counts how many of the allocated bits carry
data, so more of the one than the other is a file contradicting itself, and
unknown is what such a pair amounts to; the allocated width would be
indistinguishable from a file saying every stored bit is significant, which
`cvscene.hpp` reserves 0 to avoid. No corpus file states such a pair, so both
guards are exercised through a public static and a crafted description rather
than through a file. `DCMFile` gained the static `significantBits()`.

**`getPlaneTimestamp()` is not implemented.** The philips xml states one
acquisition time for the slide and nothing per plane, and the driver models one
plane per scene.

**`Tools::parseDicomDateTime` is new** and
`DCMFile::dicomDateTimeToEpochSeconds` now delegates to it, unchanged for
callers. The philips xml is DICOM attributes by another spelling --
`DICOM_ACQUISITION_DATETIME` is (0008,002A), the same tag the DCM driver reads
-- so the grammar belongs in core rather than once per driver.

---

## svs-acquisition-time

### `SVSScene` reports the slide's scan time and significant bits

**Module:** `slideio-svs` (exported: `SVSScene`, `SVSTools`)
**Files:** `src/slideio/drivers/svs/svsscene.hpp`,
`src/slideio/drivers/svs/svstiledscene.cpp`,
`src/slideio/drivers/svs/svssmallscene.cpp`,
`src/slideio/drivers/svs/svstools.hpp`/`.cpp`

`SVSScene` now overrides `getAcquisitionTime()`, reading the `Date` and `Time`
properties of the Aperio image description -- `Date = 12/29/09|Time = 09:59:15`
-- which is the pair Bio-Formats reads for the OME AcquisitionDate
(`SVSReader.DATE_FORMAT`, `"MM/dd/yy HH:mm:ss"`). Each scene reads its own
directory's description; Aperio repeats the property block on the thumbnail but
not on the label or the macro, whose descriptions are no more than
`label 387x463`, so an auxiliary scene that states no time of its own takes the
slide's. A description stating no `Date` or `Time` reports 0 --
`jp2k_3chnl_8bit.svs` carries an Aperio header with `AppMag` and `MPP` and
neither of those two. `SVSScene` gained two data members and a
`setAcquisitionTime()` setter, so out-of-tree code deriving from it must be
rebuilt. `SVSTools` gained `aperioDateTimeToEpochSeconds()`,
`acquisitionTimeFromDescription()` and `significantBitsFromDescription()`.

**A two-digit year uses a fixed window: 00-68 is 2000-2068, 69-99 is
1969-1999**, which is the rule `strptime`'s `%y` uses. Java's
`SimpleDateFormat`, which Bio-Formats parses this with, slides its window with
the current date, so the two libraries will disagree about a year far enough
out -- and only the fixed rule answers the same way next decade as it does
today. Every corpus file states a year in the 2000s, where the two agree.

**`Time Zone = GMT-05:00` is applied when the file states one**, which
Bio-Formats does not read at all; a zone that is absent, or stated in a spelling
the parser cannot read, leaves the text read as UTC rather than costing the
`Date` and `Time` that were perfectly readable. No corpus file states a zone, so
both paths are exercised through the public static rather than through a file.

**`getChannelSignificantBits()` reads Aperio's `Acquisition Bit Depth`.**
`jp2k_1chnl.svs` states 10 against 16-bit samples, which is exactly the case the
getter is defined for. TIFF itself has no tag for it -- BitsPerSample is the
storage width `getChannelDataType()` already reports -- and the first version of
this change concluded from the tags alone that SVS states nothing, pinned that
in a test and recorded it in TECH_DEBT. It was wrong: the value is a property of
the same header the scan time comes from. A description stating none reports 0,
which is every other corpus file.

**A stated depth wider than the sample reports 0, not itself.**
`significantBitsFromDescription` takes the storage width as a second argument --
the directory's BitsPerSample -- and refuses a value that exceeds it with a
warning. `Acquisition Bit Depth` is the camera's, and a scan written narrower
than the camera would otherwise have the getter report more significant bits
than a sample holds, which is not something a caller can shift by. It is the
same reason the PKE driver declines to read `<Bits>` from a scan profile. No
corpus file states such a pair -- `Acquisition Bit Depth` appears only in the
16-bit fluorescence files, at 10 -- so the guard is exercised through the public
static rather than through a file.

**`getPlaneTimestamp()` is not implemented.** The Aperio header states one time
for the slide and nothing per plane, and the driver models one plane per scene.

**The AFI driver inherits all of this.** An `.afi` is an index over one `.svs`
per channel and its scenes are the `SVSScene` objects those files produce, so
an afi slide began reporting both getters with this commit and no code of its
own. `fs.afi` states `Date = 01/12/10|Time = 14:38:30` and
`Acquisition Bit Depth = 10` against 16-bit samples in all three of its files.

---

## pke-acquisition-time

### `PKEScene` reports the scan's acquisition time

**Module:** `slideio-pke` (exported: `PKEScene`), `slideio-imagetools`
(`TiffDirectory`), `slideio-core` (`Tools`)
**Files:** `src/slideio/drivers/pke/pkescene.hpp`,
`src/slideio/drivers/pke/pketiledscene.cpp`,
`src/slideio/drivers/pke/pkesmallscene.cpp`,
`src/slideio/imagetools/tifftools.hpp`/`.cpp`,
`src/slideio/core/tools/tools.hpp`/`.cpp`

`PKEScene` now overrides `getAcquisitionTime()`, reading TIFFTAG_DATETIME (306)
from its own directory. Every directory of a QPTIFF carries it -- 33 of them in
`LuCa-7color_Scan1.qptiff` -- and all carry the one value, so the auxiliary
images report the same scan time as the main scene. A file stating none reports
0.

**`TiffDirectory` gained a `dateTime` field**, read in
`TiffTools::scanTiffDirTags`. That struct is shared by the SVS, AFI, SCN, PKE,
PHTIFF and OME-TIFF drivers, so all of them now carry the value whether or not
they read it, and out-of-tree code embedding a `TiffDirectory` must be rebuilt.
It is cleared when the tag is absent, unlike the `description` and `software`
strings beside it, which predate that rule and can still go stale across a
rescan of one struct.

**`Tools::parseTiffDateTime` is new** and
`NDPITiffTools::tiffDateTimeToEpochSeconds` now delegates to it, unchanged for
callers. The spelling is TIFF's rather than any one format's, and two drivers
now read it.

**Neither `getChannelSignificantBits()` nor `getPlaneTimestamp()` is
implemented, and the qptiff xml states two things that look like they should
be.** Both are decoys:

- `<Bits>12</Bits>` sits inside `<ScanProfile><root><CameraSettings>` and is
  the camera's digitisation depth, not a description of the stored pixels. Both
  corpus files store 8-bit samples -- `getChannelDataType()` reports `DT_Byte`
  for the 5-channel fluorescence scan as well as the brightfield one -- so
  reporting 12 would claim more significant bits than a sample has.
- `<Date>2017-09-25T18:54:15.6407059Z</Date>` sits inside
  `<Responsivity><Filter>` and is when that filter's response was calibrated.
  `LuCa-7color_Scan1.qptiff` states five of them, one per filter, days apart
  from each other and from the scan: DAPI's reads 2017-09-25 against a
  TIFFTAG_DATETIME of 2017-10-05.

`<ExposureTime>` is a duration per channel rather than an instant, which is
what Bio-Formats reads it as (`VectraReader`, `setPlaneExposureTime`); that
reader takes no acquisition date and no bit depth from a qptiff at all.

---

## scn-acquisition-time

### `SCNScene` reports the image's creation date

**Module:** `slideio-scn` (exported: `SCNScene`)
**Files:** `src/slideio/drivers/scn/scnscene.hpp`/`.cpp`

`SCNScene` now overrides `getAcquisitionTime()`, reading `<creationDate>` from
its own `<image>` element of the SCN xml -- the element Bio-Formats reads for
the OME AcquisitionDate (`LeicaSCNReader`). Every image of a slide states its
own, and they differ: the three of `Leica-Fluorescence-1.scn` are 13:14:38,
13:40:25 and 14:00:29 of 2012-05-02, so the macro images report their own scan
times rather than the main image's. A file stating none reports 0. `SCNScene`
gained a data member, so out-of-tree code deriving from it must be rebuilt.

**Neither `getChannelSignificantBits()` nor `getPlaneTimestamp()` is
implemented.** SCN is a TIFF, and TIFF has no tag for significant bits:
BitsPerSample is the storage width `getChannelDataType()` already reports, and
every corpus SCN is 8 bits per sample with SampleFormat unset. For the times,
the xml states one per image and none per plane -- a `<dimension>` carries `c`,
`z`, `r` and `ifd` and nothing about time -- and not one directory of any
corpus SCN carries TIFFTAG_DATETIME (0 of 18, 0 of 410, 0 of 53). A z-stack's
slices are positions in depth, not in time.

---

## ndpi-acquisition-time

### `NDPIScene` reports the scan's acquisition time

**Module:** `slideio-ndpi` (exported: `NDPIScene`, `NDPITiffTools`,
`NDPITiffDirectory`)
**Files:** `src/slideio/drivers/ndpi/ndpiscene.hpp`/`.cpp`,
`src/slideio/drivers/ndpi/ndpitifftools.hpp`/`.cpp`

`NDPIScene` now overrides `getAcquisitionTime()`, reading TIFFTAG_DATETIME
(306) from its own base directory. That is the tag Bio-Formats reads for the
OME AcquisitionDate (`NDPIReader`, `IFD.DATE_TIME`). A file stating none
reports 0, so nothing that worked stops working. `NDPIScene` and
`NDPITiffDirectory` gained data members, so out-of-tree code deriving from or
embedding either must be rebuilt; `NDPITiffTools` gained the static
`tiffDateTimeToEpochSeconds()`.

**`getChannelSignificantBits()` is deliberately not implemented.** TIFF has no
tag for it: BitsPerSample is the storage width, which `getChannelDataType()`
already reports, and `CVScene` documents 0 as meaning "unknown" precisely so a
driver that does not know cannot be mistaken for one reporting that every
stored bit is significant. Every NDPI in the corpus is 8 bits per sample with
no SampleFormat, and Bio-Formats reads nothing further either.

**`getPlaneTimestamp()` is deliberately not implemented.** Every directory of
an NDPI states the same DateTime -- the scan's -- and the driver models one
plane per scene (`getNumZSlices()` and `getNumTFrames()` are both 1, and a read
of any other index throws). With one plane and one time there is nothing a
per-plane timestamp could distinguish, and `hasPlaneTimestamps()` returning
true with a constant 0 would suggest the file separates planes in time when it
does not.

---

## dcm-plane-metadata

### `DCMScene` and `WSIScene` report significant bits, acquisition and plane times

**Module:** `slideio-dcm` (exported: `DCMScene`, `WSIScene`, `DCMFile`)
**Files:** `src/slideio/drivers/dcm/dcmscene.hpp`/`.cpp`,
`src/slideio/drivers/dcm/wsiscene.hpp`/`.cpp`,
`src/slideio/drivers/dcm/dcmfile.hpp`/`.cpp`

`DCMScene` now overrides `getChannelSignificantBits(int)`,
`hasPlaneTimestamps()`, `getPlaneTimestamp()` and `getAcquisitionTime()`;
`WSIScene` overrides the first and the last. Significant bits come from
BitsStored (0028,0101), which `DCMFile::init` read into a local and discarded.
All three classes gained data members, so out-of-tree code deriving from them
must be rebuilt. `DCMFile` gained `getBitsStored()`, `getAcquisitionTime()`,
`getContentTime()` and the static `dicomDateTimeToEpochSeconds()`.

**`getChannelSignificantBits()` deliberately differs from Bio-Formats**, as it
does for ZVI. `DicomReader` sets `bitsPerPixel` from BitsAllocated (0028,0100),
the storage width that `getChannelDataType()` already gives; slideio reports
BitsStored. A 12-bit detector kept in 16-bit samples -- `series/series_1`,
`CT-MONO2-12-lomb-an2`, the mammograms under `benigns_01` -- reads 16 in
Bio-Formats and 12 here.

**A palette image reports 0.** BitsStored is 8 in `US-PAL-8-10x-echo`, but it
is the width of the index into the lookup table, whose entries are 16 bits and
whose expansion the scene reports as three 16-bit channels. 8 would answer a
question about a different number.

**The plane time is ContentDate (0008,0023) with ContentTime (0008,0033); the
origin is the acquisition time.** In a series of one file per slice, the
acquisition time is commonly written once for the whole series --
`series/series_1` states 15:44:52.000000 in all fifteen files -- while the
content time is what moves from slice to slice, 15:44:52.570999, .603001 and so
on. Bio-Formats also reports ContentDate/ContentTime as the OME AcquisitionDate
for DICOM (`DicomReader.getTimestamp`), but flattens the two into one value; the
split into origin plus offset is what `CVScene` asks for, and it is why the
fifteen slices here read 0.571 to 1.009 rather than all reading the same
instant.

**Only a series of one file per plane reports plane timestamps.** A single
multi-frame object states one ContentTime for all of its frames --
`XA-MONO2-8-12x-catheter` holds twelve and states no ContentTime at all -- and
one time repeated across twelve frames of a cine loop describes the object, not
a plane. The same applies to a WSI pyramid, whose files are resolutions of one
plane rather than planes.

**Opening any DICOM object now reads six more tags.** AcquisitionDateTime,
AcquisitionDate, AcquisitionTime, ContentDate, ContentTime and
TimezoneOffsetFromUTC (0008,0201) are read in `DCMFile::init`, and a file
stating none of them reports 0 and false, so nothing that worked stops working.

---

## czi-plane-metadata

### `CZIScene` reports significant bits, plane timestamps and acquisition time

**Module:** `slideio-czi` (exported: `CZIScene`, `CZISlide`, `CZISubBlock`)
**Files:** `src/slideio/drivers/czi/cziscene.hpp`/`.cpp`,
`src/slideio/drivers/czi/czislide.hpp`/`.cpp`,
`src/slideio/drivers/czi/czisubblock.hpp`/`.cpp`

`CZIScene` now overrides `getChannelSignificantBits(int)`,
`hasPlaneTimestamps()`, `getPlaneTimestamp()` and `getAcquisitionTime()`.
Significant bits come from a `<Channel>`'s `ComponentBitCount`, falling back to
`Information/Image/ComponentBitCount`; the timestamps come from each
sub-block's `<METADATA><Tags><AcquisitionTime>`, which the driver did not read
before, measured from `Information/Image/AcquisitionDateAndTime`. A file
stating none of these reports 0 and false, so nothing that worked stops working.

All three classes gained data members, so out-of-tree code deriving from them
must be rebuilt. `CZISlide` gained `hasAcquisitionTime()`,
`getAcquisitionTime()` and `getComponentBitCount()`; `CZISubBlock` gained
`metadataPosition()`, `metadataSize()`, `hasAcquisitionTime()`,
`acquisitionTime()` and `setAcquisitionTime()`.

**Opening a CZI now reads each sub-block's metadata.** It is one short read per
block, taken where the reader already sits after the sub-block header, and the
XML is parsed only when the text contains `AcquisitionTime` at all -- but a
mosaic of many thousands of tiles does that many more reads at open time than it
did, and a metadata block larger than the reader's 4 KB window costs a refill on
top.

**A plane built of many tiles reports the earliest time its tiles state.** The
tiles of one plane are acquired over a span -- 31 seconds across the 87 tiles of
`doughnut.czi` -- and the start of that span is the one point in it that does
not depend on the order the sub-block directory happens to list them in.
Bio-Formats takes the first sub-block indexed at the coordinate
(`ZeissCZIReader`, `planes.get(index.get(0))`), which is the same tile wherever
the directory is written in acquisition order.

**An attachment scene reports no significant bits and no acquisition time.** The
label and the slide preview are CZIs embedded in the file, with metadata of their
own that the driver does not parse -- `jxr-16bit-4chnls.czi` states an
`AcquisitionDateAndTime` for its label 83 minutes from the main image's. Giving
those scenes the slide's channels and acquisition time would have reported 12
significant bits for 8-bit samples and a time the file contradicts, so both read
0. They do still get plane timestamps where their own sub-blocks state them,
measured from the earliest of those planes.

### A CZI scene whose Z blocks start above zero reported one time frame too many

**Module:** `slideio-czi` (`CZIScene::getNumTFrames`)
**Files:** `src/slideio/drivers/czi/cziscene.cpp` (`compute4DParameters`)

`compute4DParameters` handles four arrangements of the T and Z bases. Three
assign the frame count; the fourth -- T based at 0, Z at a fixed index above 0 --
**incremented** it instead, so a scene of one time frame reported two. The slide
preview of `jxr-16bit-4chnls.czi` is such a scene, and `getNumTFrames()` on it
returns 1 rather than 2 from this commit. Anything iterating that range was
reading a frame that holds nothing.

### `Tools::parseIso8601` replaced OME-TIFF's private copy

**Module:** `slideio-core` (exported: `Tools`), `slideio-ometiff` (`OTTools`)
**Files:** `src/slideio/core/tools/tools.hpp`/`.cpp`,
`src/slideio/drivers/ome-tiff/ottools.cpp`

`Tools::parseIso8601(const std::string&)` is new: an xsd:dateTime as seconds
since the Unix epoch, fraction kept, `std::nullopt` where the text cannot be
read. `OTTools::parseAcquisitionDate` now delegates to it and returns the whole
second, unchanged for every input it accepted before; the civil-date arithmetic
it used to carry is gone from the OME-TIFF driver. Purely additive for callers.

---

## zvi-plane-metadata

### `ZVIScene` reports significant bits, plane timestamps and acquisition time

**Module:** `slideio-zvi` (exported: `ZVIScene`, `ZVIImageItem`, `ZVIUtils`)
**Files:** `src/slideio/drivers/zvi/zviscene.hpp`/`.cpp`,
`src/slideio/drivers/zvi/zviimageitem.hpp`/`.cpp`,
`src/slideio/drivers/zvi/zviutils.hpp`/`.cpp`

`ZVIScene` now overrides `getChannelSignificantBits(int)`,
`hasPlaneTimestamps()`, `getPlaneTimestamp()` and `getAcquisitionTime()`,
reading `ACQUISITION_BIT_DEPTH` (531) and `CAMERA_IMAGE_ACQUISITION_TIME`
(1025) from the per-item tags. A file stating neither reports 0 and false, so
nothing that worked stops working; `ZVIScene` and `ZVIImageItem` gained data
members, so out-of-tree code deriving from either must be rebuilt.

`ZVIUtils` gained `acquisitionTimeToEpochSeconds`.

**`getChannelSignificantBits()` deliberately differs from Bio-Formats.** Its
`BaseZeissReader` sets `bitsPerPixel` from the pixel type -- the storage width --
and uses tag 531 only as a metadata key name. `Zeiss-1-Stacked.zvi` states 14
with 16-bit samples, so Bio-Formats reports 16 there and slideio reports 14.
14 is what the getter is documented to mean and what the camera filled, but a
caller comparing the two libraries will see the difference.

---

## vsi-resolution-units

### `vsi::Volume` stores length in metres

**Module:** `slideio-vsi` (exported: `vsi::Volume`, `vsi::VSITools`)
**Files:** `src/slideio/drivers/vsi/volume.hpp`/`.cpp`,
`src/slideio/drivers/vsi/vsitools.hpp`/`.cpp`,
`src/slideio/drivers/vsi/vsifile.cpp`
**Related:** `TECH_DEBT.md` §27, now retired

X, Y and Z resolution were scaled by a hardcoded `1e-6` while the file stated
the unit beside the value — `RWC_FRAME_UNIT` for X and Y, a sibling `UNITS` for
Z. Every file seen states `10^-6m^1`, so the factor was right and the defect
latent; a file stating anything else was silently wrong by the difference.

| Removed | Replaced by |
|---|---|
| `setResolution(const Resolution&)` | `setResolution(double rawX, double rawY, const std::string& unit)` |
| `setZResolution(double)` | `setZResolution(double raw, const std::string& unit)` |

Both convert on the way in and store nothing when the unit cannot be read, so
`Volume` now holds length in metres on the same terms as it holds time in
seconds. `VSITools` gained `unitToMeters`.

`unitToSeconds` changes behaviour in one respect: a unit raised to a power other
than one is now refused. It previously accepted `s^2` and `s^-1` as seconds
because it validated the power's syntax without reading its value. Both parsers
now share one implementation, so `m^2` — an area — is likewise not a length.

---

## converter-time-increment

### The OME-TIFF converter states the time interval as `TimeIncrement`

**Module:** `slideio-converter` (output metadata only)
**File:** `src/slideio/converter/tiffconverter.cpp`

The converter wrote the interval between time points as `PhysicalSizeT`, which
is not an OME-XML attribute -- the schema names it `TimeIncrement`, with
`TimeIncrementUnit`. Only slideio could read the value back; Bio-Formats and
anything else reading the written file got no time interval at all.

It now writes `TimeIncrement` and `TimeIncrementUnit="s"`, the unit
`getTFrameResolution()` reports in. `PhysicalSizeT` is no longer written. The
OME-TIFF reader still accepts it on input, so files slideio wrote before this
change keep reading correctly; a consumer that parsed `PhysicalSizeT` out of
slideio output must move to `TimeIncrement`.

`TiffConverter::createOMETiffDescription()` moved from private to protected so
the written metadata can be asserted on without going through a file.

---

## ometiff-plane-times

### `OTScene` reports significant bits, acquisition time and plane timestamps

**Module:** `slideio-ometiff` (exported: `ometiff::OTScene`, `ometiff::OTTools`)
**Files:** `src/slideio/drivers/ome-tiff/otscene.hpp`/`.cpp`,
`src/slideio/drivers/ome-tiff/ottools.hpp`/`.cpp`

`OTScene` now overrides `getChannelSignificantBits(int)`,
`hasPlaneTimestamps()`, `getPlaneTimestamp()` and `getAcquisitionTime()`, reading
`Pixels/@SignificantBits`, `Image/AcquisitionDate` and `Plane/@DeltaT`
respectively. A scene whose file states none of these reports 0 / false, as
before, so nothing that worked stops working — but `OTScene`'s data members
changed, so out-of-tree code deriving from it must be rebuilt.

`OTTools` gained `timeUnitToSeconds`, `parseAcquisitionDate`,
`collectPlaneTimestamps`, `readZSliceResolution` and `readTFrameResolution`.
`convertToSeconds` is unchanged but now has no caller in the driver; it is left
in place because it is exported and tested.

### `getTFrameResolution()` was scaled by the Z unit

**Module:** `slideio-ometiff` (behaviour only)
**File:** `src/slideio/drivers/ome-tiff/otscene.cpp`

Reading `PhysicalSizeT` consulted **`PhysicalSizeZUnit`** for its unit. Two ways
that went wrong, both silent: a file stating both got its time scaled by a
length unit — which `convertToSeconds` does not recognise, so it returned the
number unchanged with a warning — and a file stating `PhysicalSizeTUnit` but no
`PhysicalSizeZUnit` had its time unit ignored altogether, so a value in
milliseconds was reported as seconds.

It now reads `PhysicalSizeTUnit`, and an unreadable unit yields 0 rather than an
unscaled number, matching how the plane timestamps and `vsi::Volume` treat a
unit they cannot parse. A caller that had compensated for the old behaviour
must stop.

No image in the corpus states `PhysicalSizeT`, so nothing observable changes for
the test suite; the fix is covered by unit tests on `OTTools::readTFrameResolution`.

---

## vsi-timestamps

### `CVScene` gained bit-depth and per-plane timestamp virtuals

**Module:** `slideio-core` (exported: `CVScene`)
**Files:** `src/slideio/core/cvscene.hpp`,
`src/slideio/slideio/scene.hpp`/`.cpp`

`CVScene` gained `getChannelSignificantBits(int)`, `hasPlaneTimestamps()`,
`getPlaneTimestamp()` and `getAcquisitionTime()`. Out-of-tree `CVScene`
subclasses and binaries using the old vtable must be rebuilt before they are
used with libraries from this branch. The methods have defaults, so source
changes are not required.

`getChannelSignificantBits(int)` takes a channel index and returns **0 when the
file does not record the significant bits**. It does not fall back to the
channel storage width -- callers wanting that should use
`getChannelDataType(int)`, which is what the width was being derived from
anyway. A caller that treated a non-zero result as always meaningful must now
handle 0.

### `vsi::Volume` stores time in seconds

**Module:** `slideio-vsi` (exported: `vsi::Volume`)
**Files:** `src/slideio/drivers/vsi/volume.hpp`/`.cpp`,
`src/slideio/drivers/vsi/vsifile.cpp`

A raw value and the unit it was recorded in used to arrive through separate
setters, and the getters did the conversion. They now arrive together and are
converted on the way in, so everything a `Volume` holds is already in seconds:

| Removed | Replaced by |
|---|---|
| `setTResolution(double)` + `setTResolutionUnit(const std::string&)` | `setTResolution(double raw, const std::string& unit)` |
| `setPlaneTimestamps(std::vector<double>)` + `setPlaneTimestampUnit(const std::string&)` | `setPlaneTimestamps(const std::vector<double>& raw, const std::string& unit)` |

Two behaviour changes come with it. A unit that cannot be parsed now stores
**nothing** rather than a raw number the getter would scale later, so a non-zero
`getPlaneTimestampCount()` guarantees every value in the list is in seconds —
previously the list could be full of numbers in an unknown unit. And
`getPlaneTimestampByIndex()` no longer falls back to a scale of 1.0 when the
unit is unreadable; that fallback returned milliseconds labelled as seconds.

`Volume` is exported and its data members changed, so out-of-tree code that
constructs, copies or derives from it must be rebuilt, not merely recompiled
against the new header.

Note what this does **not** cover: X, Y and Z resolution are still scaled by a
hardcoded `1e-6` and ignore the unit the file states beside the value. That is
recorded as [`TECH_DEBT.md` §27](TECH_DEBT.md#27-vsi-scales-x-y-and-z-resolution-by-a-hardcoded-1e-6-and-ignores-the-unit-the-file-states),
not fixed here.

---

## v2.10.0

### The installed tree moved, and the Linux libraries gained an SONAME

**Module:** all (installation layout only)
**Files:** `CMakeLists.txt`, `cmake-scripts/packaging.cmake`,
`cmake-scripts/slideioConfig.cmake.in`

Three changes to what `cmake --install` (and `install.py -a install`) writes.
None of them changes a signature, and code that links against a build tree is
unaffected.

**On Linux and macOS the shared libraries are no longer installed into `bin/`.**
They were written to both `lib/` and `bin/` -- two copies of every `.so` -- and
are now written to `lib/` alone. A consumer whose build points at
`<prefix>/bin` for libraries has to point at `<prefix>/lib` instead. Windows is
unchanged: DLLs in `bin/`, import libraries in `lib/`.

**On Linux the libraries now carry an SONAME of `<major>.<minor>`.**
`libslideio.so` becomes a symlink to `libslideio.so.2.10`, and likewise for the
other fifteen. Anything that names a library file literally rather than linking
`-lslideio` has to account for the symlink. macOS and Windows are unchanged, and
deliberately so -- see
`software-docs/specs/2026-09-13-ci-library-distribution-design.md` for why
versioning the dylibs would break `FIX_MACOS_RPATH` silently.

**The install is now split into CPack components** -- `Runtime`, `Development`
and `DebugSymbols`. A plain `cmake --install` with no `--component` still writes
the whole tree, so this only matters to someone who wants a subset.

Alongside these, the tree gained `lib/cmake/slideio/slideioConfig.cmake`, so a
consumer can replace hand-wired include and library paths with:

```cmake
find_package(slideio 2.10 REQUIRED)
target_link_libraries(myapp PRIVATE slideio::slideio)
```

### `SLIDEIO_VERSION` was 2.9.2 in a 2.10.0 tree

**Module:** `slideio` (exported: `slideio::getVersion()`,
`ImageDriverManager::getVersion()`)
**File:** `src/slideio/slideio/slideio_def.hpp`

`getVersion()` returned `"2.9.2"` from every 2.10.0 build: the constant is a
literal and had not been updated with `projectVersion`. It now returns
`"2.10.0"`, and CMake configure fails if the two ever disagree again.

Code that compared the returned string against `"2.9.2"` to detect a 2.10 build
was relying on the bug and will now take the other branch. The constant is
visible to anything including `slideio_def.hpp`, so a consumer that baked it in
at compile time needs a rebuild.


### `Scene` block reads may now overlap

**Module:** `slideio-core` (exported: `CVScene::supportsConcurrentReads()`)
**Files:** `src/slideio/core/cvscene.hpp`/`.cpp`, and every converted driver

Reads of one `Scene` were thread-safe and fully serialised: no two block reads
of one scene ever ran at the same time. For the scenes of SVS, PHTIFF, AFI,
PKE, SCN, NDPI, CZI, VSI, OME-TIFF and ZVI they now run concurrently — ten of
the twelve formats. DCM and GDAL are unchanged;
`CVScene::supportsConcurrentReads()` reports which applies. See
`software-docs/specs/2026-09-08-ometiff-concurrent-reads-design.md` for the
OME-TIFF conversion specifically, and
`software-docs/specs/2026-09-09-zvi-concurrent-reads-design.md` for ZVI's,
which was done in `extern/pole` and carries a single-threaded read cost of its
own — see "pole gained a positional read path" below.

No signatures changed and there is no source or binary incompatibility. The
break is behavioural: code that relied on reads of one scene being mutually
exclusive in order to protect **its own** state must now take its own lock.

See `software-docs/specs/2026-09-07-parallel-read-block-design.md`.

**One gap closed, one still open.** Two gaps were recorded here in what was
actually verified for OME-TIFF, because this entry is what turns the
eight-format claim into a nine-format one. The first has since been discharged;
the second has not.

- **~~No ThreadSanitizer run exists for `slideio_ometiff_tests`.~~ Closed
  2026-09-29.** The run was done on WSL Ubuntu 24.04 (gcc 13.3.0, conan 2.32.0)
  against the `v2.10.0` tree, built `-c debug` with
  `-fsanitize=thread -g -O1`: **`slideio_ometiff_tests` ran its 4 concurrency
  tests, all passed, 0 ThreadSanitizer warnings.** The other nine converted
  drivers were run in the same pass — 34 concurrency tests across
  `slideio_tests`, `slideio_ndpi_tests`, `slideio_vsi_tests`,
  `slideio_pke_tests` and `slideio_phtiff_tests`, all passed, 0 warnings,
  nothing skipped. Instrumentation was verified rather than assumed
  (`libtsan.so.2` linked, `__tsan` symbols present in both the test binary and
  `libslideio-ometiff_d.so`), so the clean result is not a build that quietly
  dropped the flag.

  Two things about that run are worth knowing before repeating it. TSan aborts
  with `unexpected memory mapping` on this kernel unless the process runs under
  `setarch $(uname -m) -R`; the usual `sysctl vm.mmap_rnd_bits=28` needs root.
  And Conan **built OpenCV from source** in that environment, so OpenCV was
  instrumented and statically linked into the slideio libraries — which is how
  the transformer races in `TECH_DEBT.md` §29 became visible. A run against
  prebuilt Conan binaries cannot see them.

  The `tsan-linux` CI job still covers only the mechanism-level suites
  (`FileReader.*`, `ContextPool.*`) and still cannot run the driver suites,
  which need the image corpus CI does not carry. This closure is therefore a
  one-off manual result, not standing coverage.
- **Still open. The concurrent-read harness proves cross-file-in-one-read only for
  channel-split slides.** `TestTools::concurrentReadIdentityTest` reads only
  z=0/t=0, because `CVScene::readResampledBlockChannels` and
  `readResampledLevelBlockChannels` both pass a literal `0, 0`
  (`cvscene.cpp:49`, `:289`). That is exercised for OME-TIFF via the
  channel-split `tubhiswt-4D` fixture; slides that split files by **z or t**
  instead — `Multifile/multifile-Z1..Z5` is exactly that shape — have **no**
  concurrent-read gate at all. Closing this needs `TestTools` extended to vary
  z/t, which changes the harness all ten concurrent drivers share, so it
  belongs in its own change with all ten suites re-run.

### The classes and members the concurrent-read work removed or changed

Part of the same work as above, and grouped here because a reader needs to see
at a glance which of these break a **build** and which break a **binary**.

**Source breaks — deleted types.** Both carried an export macro, so both were
linkable out of tree:

| Deleted | Module | Was in |
|---|---|---|
| `slideio::TIFFMessageHandler` | `slideio-imagetools` | `imagetools/tiffmessagehandler.hpp` |
| `slideio::NDPITIFFMessageHandler` | `slideio-ndpi` | `drivers/ndpi/ndpitiffmessagehandler.hpp` |

Each was RAII over libtiff's **process-global** error and warning handlers:
the constructor swapped them, the destructor restored them. Two threads reading
at once wrote the same globals outside any lock, so scoped swapping had to go.
The handlers are now installed once and never swapped again. The header
`tiffmessagehandler.hpp` remains and exports `installTiffMessageHandlers()`;
`ndpitiffmessagehandler.hpp` exports `installNDPITiffMessageHandlers()`. A
caller that scoped one of these to capture libtiff diagnostics has no
replacement for the scoping — the handlers now route to the slideio log for the
life of the process.

**Source breaks — removed accessors.** Each returned or lazily opened a scene's
single shared `TIFF*`, which is exactly what could not survive concurrent
reads. A read now borrows a handle from a `ContextPool` for the duration of one
block read; there is no scene-owned handle to hand out:

| Removed | Module | Class was exported as |
|---|---|---|
| `NDPIFile::getTiffHandle()` | `slideio-ndpi` | `SLIDEIO_NDPI_EXPORTS` |
| `PKEScene::getFileHandle()`, `PKEScene::makeSureFileIsOpened()` | `slideio-pke` | `SLIDEIO_PKE_EXPORTS` |
| `SVSScene::getFileHandle()`, `SVSScene::makeSureFileIsOpened()` | `slideio-svs` | `SLIDEIO_SVS_EXPORTS` |
| `SCNScene::getFileHandle()` | `slideio-scn` | `SLIDEIO_SCN_EXPORTS` |

`makeSureFileIsOpened()` was itself a race — two threads could both find the
keeper invalid and both open — and pool acquisition subsumes it. The nearest
replacement is `NDPIFile::acquireContext()`; on the scenes the pool is private
to the concrete scene class and there is no public equivalent.

**Source breaks — changed signatures:**

| Changed | Module | Was → is |
|---|---|---|
| `EtsFile::readTile` | `slideio-vsi` | gained an `EtsReadContext&` before `output`, and is now `const` |
| `EtsFile::readTilePart` | `slideio-vsi` | gained an `EtsReadContext&` before `tileRaster`, and is now `const` |
| `vsi::VSIStream::VSIStream` | `slideio-vsi` | `VSIStream(std::string&)` → `VSIStream(const std::string&)`, plus a new `VSIStream(std::shared_ptr<const FileReader>)` overload |
| `CZISlide::readFileHeader` | `slideio-czi` | `readFileHeader(FileHeader&)` → `readFileHeader(uint64_t pos, FileHeader&)` |
| `CZISlide::readBlock` | `slideio-czi` | became `const` |
| `ometiff::TiffData::init` | `slideio-ometiff` | `init(filePath, TIFFFiles*, ...)` → `init(filePath, TIFFFiles&, ...)` |
| `ometiff::TiffData::readTile` | `slideio-ometiff` | gained a `TIFFFiles&` parameter before `rasters` |
| `ometiff::TiffData::readTileChannels` | `slideio-ometiff` | gained a `libtiff::TIFF*` parameter before `raster` |
| `OTScene::getNumTiffFiles()` | `slideio-ometiff` | unchanged signature, changed meaning: was "handles currently open" (the scene's shared map), is now "distinct files referenced" (counted from `m_tiffData`'s paths) |

The `EtsReadContext&` parameters are the scratch buffer that used to be a
member of `EtsFile` — a member that two concurrent tile reads would have
resized under each other, producing corrupted tiles rather than an exception.
The `VSIStream` change is incidental (the old constructor took a non-const
reference to a string it did not modify, so it could not be called with a
temporary or a `const std::string`).

The `TiffData`/`OTScene` changes are OME-TIFF's version of the same shape:
`TIFFFiles`, formerly a single map owned by the scene (`OTScene::m_files`),
is now a collection held per-thread inside an `OTReadContext` borrowed from a
`ContextPool`, because one tile read can span several `TiffData` naming
different files. `TiffData::init` already raised on a null pointer, so taking
a reference removes a check rather than adding a risk. See
`software-docs/specs/2026-09-08-ometiff-concurrent-reads-design.md` §4.

**ABI/layout breaks.** These change the size of a type, so anything holding one
**by value** must be recompiled, not merely relinked. None of the three types
changed its public interface:

| Type | Module | Change |
|---|---|---|
| `TIFFKeeper` | `slideio-imagetools` | lost `std::shared_ptr<TIFFMessageHandler> m_messageHandler` |
| `NDPITIFFKeeper` | `slideio-ndpi` | lost `std::unique_ptr<NDPITIFFMessageHandler> m_messageHandler` |
| `ometiff::OTScene` | `slideio-ometiff` | lost `TIFFFiles m_files`, gained a `ContextPool` member |

Both `TIFFKeeper`/`NDPITIFFKeeper` members existed to scope a handler swap per
keeper, which is what §4.4 of the design removed. `OTScene::m_files` moved to
a per-thread `OTReadContext` for the same reason every other converted driver
moved its scene-owned handle into a context: a shared `libtiff::TIFF*` cannot
survive concurrent reads. A caller that holds any of these three types by
value, or embeds one in a type of its own, sees a differently-sized object; a
caller that only calls methods through a pointer or reference is unaffected
at source level but still needs a
matching build.

### `VsiFileScene` now throws on an unopenable file at first read, not construction

**Module:** `slideio-vsi`
**File:** `src/slideio/drivers/vsi/vsifilescene.hpp`/`.cpp`

Part of the same work as above. `VsiFileScene` used to open its file handle
eagerly in `init()`, so a file that could not be opened threw at scene
construction. Making the scene safe for concurrent reads moved that handle
into a lazily-constructed `ContextPool`, so the same failure now surfaces at
the scene's first read instead.

In practice the window this opens is narrow: `VSIFile` has already opened the
same path successfully before the scene is constructed, so a file that fails
here has typically changed state (permissions, deletion, a network mount
dropping) between that check and the first read. Still a real change for any
caller that wrapped scene construction, rather than the first read, in a
try/catch to detect an unopenable file.

### OME-TIFF: `getOrOpen` now runs at read time too, not only at construction

**Module:** `slideio-ometiff`
**File:** `src/slideio/drivers/ome-tiff/tiffdata.cpp`

Before this branch, `TiffData::init` opened every member file up front via
`TIFFFiles::getOrOpen` and cached the handle for the scene's lifetime, so a
file that was later unlinked did not affect an already-open scene: every read
kept succeeding. Making OME-TIFF reads concurrent moved the file collection
into a per-read context borrowed from a `ContextPool`, and `TiffData::readTile`
now calls `getOrOpen` again on each read to resolve a handle from that
context's collection.

This changes failure timing under file removal, not data correctness: if a
member file is unlinked after the slide is opened, a read whose context has
already opened that file keeps reading the warm handle (POSIX unlink
semantics), while a read whose context has not yet opened it now throws where
it previously would have succeeded, because there is no longer a
scene-lifetime cache to fall back on.

### `slideio-base` was merged into `slideio-core`

**Modules:** `slideio-base` (removed), `slideio-core` (exported: `SLIDEIO_CORE_EXPORTS`)
**Files:** all of `src/slideio/base/` → `src/slideio/core/`

`slideio-base` no longer exists. Its types now live in `slideio-core`, which is
the bottom layer of the module hierarchy. The base/core split was a distinction
without an architectural rule: nothing decided which of the two a new
fundamental type belonged in, and every target that linked `slideio-base`
already linked `slideio-core`.

Three separate things break for out-of-tree callers.

**1. Include paths moved.** For the six installed headers that survive:

| Was | Now |
|---|---|
| `slideio/base/rect.hpp` | `slideio/core/rect.hpp` |
| `slideio/base/size.hpp` | `slideio/core/size.hpp` |
| `slideio/base/range.hpp` | `slideio/core/range.hpp` |
| `slideio/base/resolution.hpp` | `slideio/core/resolution.hpp` |
| `slideio/base/slideio_enums.hpp` | `slideio/core/slideio_enums.hpp` |
| `slideio/base/slideio_structs.hpp` | `slideio/core/slideio_structs.hpp` |

Fails at preprocessing with a file-not-found. The fix is a path swap.

**2. `base.hpp` and `slideio_base_def.hpp` were deleted.** Also preprocess-time,
but the fix is not a path swap. `slideio/base/base.hpp` was an umbrella over
`exceptions.hpp` and `slideio_enums.hpp`; include whichever of the two you
actually use (`exceptions.hpp` is not an installed header — if you relied on it,
you were including a private header). `SLIDEIO_BASE_EXPORTS` is gone; the macro
is now `SLIDEIO_CORE_EXPORTS`, from `slideio/core/slideio_core_def.hpp`.

**3. The `slideio-base` binary is no longer built, installed, or shipped.** A
build script that links or copies `slideio-base`, `libslideio-base.so`,
`libslideio-base.dylib`, `slideio-base.dll`, or their `_d` debug variants fails
at link or load time with no source-level hint. The migration is to drop the
entry: `slideio-core` provides those symbols, and every consumer that linked
`slideio-base` already linked `slideio-core`.

Reachability of these symbols before this change differed by platform. The
top-level `CMakeLists.txt`'s `ARCHIVE DESTINATION lib` block never listed
`${BASE_LIB_NAME}` — only `RUNTIME DESTINATION bin` did — so `slideio-base.lib`
was never installed on Windows. An out-of-tree consumer working from the
install tree got `slideio-base.dll` with no import library and could not link
`logMessage`, `setLogThreshold`, `logThresholdPtr`, `compressionToString`, or
`RuntimeError::log` at all. On Linux and macOS, `libslideio-base.so`/`.dylib`
was installed and default visibility made those same symbols linkable. This
merge improves the Windows case: `${CORE_LIB_NAME}` is in the `ARCHIVE
DESTINATION lib` block, so `slideio-core.lib` is installed and those symbols
are linkable on Windows for the first time.

### `NDPITIFFMessageHandler` is no longer copyable

**Module:** `slideio-ndpi` (exported: `SLIDEIO_NDPI_EXPORTS`)
**File:** `src/slideio/drivers/ndpi/ndpitiffmessagehandler.hpp`

The copy constructor and copy assignment operator are now `= delete`. Declaring
copy deleted also suppresses the implicit move constructor and move assignment
operator, so the type is neither copyable nor movable.

The class is RAII over libtiff's process-global error and warning handlers: it
saves them in the constructor and restores them in the destructor. A copy saved
the same two handlers twice and restored them twice, the second restore
overwriting whatever the intervening scope had installed. There was no in-tree
copy of it; every use is a stack local or a `std::unique_ptr` member, and the
`unique_ptr` moves the pointer rather than the object.

Migration for callers: hold it by value in the scope that needs it, or through
a `unique_ptr`/`shared_ptr`. There is nothing a copy did that a second
default-constructed instance does not do correctly.

How reachable this was out of tree differs by platform, and the entry is kept for the
cautious case: the class carried no export macro before this change, so on Windows it
was not in `slideio-ndpi`'s import library and no out-of-tree caller could link it at
all. On Linux and macOS default visibility left it linkable, so a consumer there could
have copied one.

### `NDPITIFFKeeper` moved header and became move-only

**Module:** `slideio-ndpi`
**Files:** `src/slideio/drivers/ndpi/ndpitiffkeeper.hpp` (new),
`src/slideio/drivers/ndpi/ndpitifftools.hpp`

The class was defined inline in `ndpitifftools.hpp` and was not exported. It now
lives in its own `ndpitiffkeeper.hpp` and is `SLIDEIO_NDPI_EXPORTS`.

Removed:

- The copy constructor and copy assignment operator (`= delete`).
- `operator libtiff::TIFF*()` (implicit conversion to the raw handle).
- `operator=(libtiff::TIFF*)`.

Changed:

- Both constructors are `explicit`; a `(const std::string& filePath)`
  constructor was added, and it installs the message handler before opening.
- A move constructor and move assignment operator were added.

Migration for callers: the same as for `TIFFKeeper` under v2.9.0 — call
`.getHandle()` where the implicit conversion was relied on, and `.reset(handle)`
where a raw handle was assigned in. The old `operator=` overwrote the member
without closing what it replaced, and leaked.

Note also a **behaviour** change that is not an API break: both keeper constructors
now install `NDPITIFFMessageHandler`, which the keeper previously never did. The
driver already installed one as a stack local at its own entry points
(`ndpiimagedriver.cpp:26`, `ndpiscene.cpp:132`, `:369`, `:418`), so on those paths
nothing changes — the keeper's handler simply nests inside the driver's. What changes
is code that reaches libtiff outside those scopes, by calling `NDPITiffTools`
directly: NDPI libtiff errors there now raise a runtime error instead of printing to
stderr. See `software-docs/TECH_DEBT.md` §1 problem 6.

### The log line's thread-id field is decimal again on macOS and Linux

**Module:** `slideio-core` (exported: the three functions in `logcontract.hpp`)
**File:** `src/slideio/core/log.cpp`

No signature changed; what changed is the text `slideio` writes to stderr, which
the logging design spec (§4.6) pins field-for-field because users' log scrapers
read it. The thread-id field was produced by streaming
`std::this_thread::get_id()`, and the formatting of `std::thread::id` is
implementation defined. libstdc++ and MSVC print a decimal number, which matched
the glog format the spec reproduces, but libc++ prints the underlying `pthread_t`
as a hex pointer, so on macOS (and any libc++ build of Linux) the line came out
as:

```
E20260824 15:07:46.676435 0x1f2755d80 widget.cpp:42] payload 9021
```

where §4.6 specifies a decimal OS thread id in that position. It now asks the OS
directly -- `GetCurrentThreadId` on Windows, `pthread_threadid_np` on macOS,
`gettid` elsewhere -- and prints:

```
E20260824 15:40:52.832592 5686447 exceptions.cpp:10] payload 9021
```

**Who is affected.** Only non-MSVC, non-libstdc++ builds, where this restores
the documented format rather than departing from it. A scraper written against a
macOS build's actual output -- matching `0x[0-9a-f]+` in the third field, or
skipping a fixed number of characters to reach the location field -- will stop
matching. A scraper written against §4.6, or against a Windows or libstdc++
build, is unaffected. The numeric value is not comparable across platforms or
with the previous value on the same platform; it identifies a thread within one
process run and nothing more.

### Driver file-pattern matching changed on Linux and macOS

**Module:** `slideio-core` (exported)
**Files:** `src/slideio/core/tools/tools.cpp`, `src/slideio/drivers/ome-tiff/otimagedriver.cpp`

No signature changed. What changed is which files `ImageDriver::canOpenFile`
claims, and therefore which driver `ImageDriverManager` selects. Two separate
corrections, pulling in opposite directions.

**1. Matching is now case-insensitive off Windows.** `Tools::matchPattern` used
`PathMatchSpecW` on Windows and `wildmat` elsewhere; the first ignores case and
the second does not. A slide named `SCAN.OME.TIFF` or `IMAGE.SVS` opened on
Windows and failed with "Cannot find driver for file" on Linux and macOS. Both
platforms now behave as Windows always has, so `canOpenFile` returns `true` for
upper- and mixed-case extensions where it previously returned `false`. Out-of-tree
code that relied on the rejection -- using `canOpenFile` to filter a directory
listing, say -- will now see those files accepted. Folding is ASCII-only, so a
non-ASCII extension is still matched byte-for-byte off Windows, which Windows
itself would fold.

**2. The OME-TIFF driver no longer claims names merely ending in "ome".** Its
pattern listed `*ome.tiff` without the separating dot, so `genome.tiff` and
`myome.tiff` matched. Since `ImageDriverManager` takes the first driver whose
`canOpenFile` answers `true`, such a file could be routed to the OME-TIFF driver
and fail there rather than reaching the driver that should have handled it.
This one was wrong on every platform, Windows included, and the fix narrows
matching: files of that shape are no longer claimed.

### OpenCV moved to 4.14.0 from conan center

**Modules:** all (the OpenCV-based interface: `CVSlide`, `CVScene`, `CVTools`)
**Files:** every `conanfile.txt`/`conanfile.py` under `src/`, `build-dependencies.sh`,
`build-dependencies.ps1`, `auxfiles/upload-dependencies.sh`,
`auxfiles/remove-dependencies.sh`

The requirement is now `opencv/4.14.0`, the conan center recipe, in place of
`opencv/4.10.0@slideio/stable`. No signature changed, but the OpenCV-based
interface passes `cv::Mat`, `cv::Rect` and `cv::Size` across the library
boundary, so an out-of-tree caller has to be compiled against the same OpenCV
slideio was. Linking a consumer built against 4.10.0 to a slideio built against
4.14.0 is undefined; rebuild the consumer.

The `@slideio/stable` fork existed for one reason: with `imgcodecs=False` --
which every profile in `conan/` sets -- OpenCV 4.10.0's
`modules/highgui/src/window_w32.cpp` failed to compile, because the
`showSaveDialog` fallback called `CV_LOG_WARNING` without its tag argument. The
fork carried a patch deleting that line, plus `INSTALL_TESTS=False`. Upstream
now passes `NULL` as the tag, so the patch has nothing left to do and the fork
is retired: `build-dependencies` no longer creates an opencv package, and
`CONAN_INDEX_HOME` is no longer consulted for one.

Every option the profiles set (`ml`, `dnn`, `gapi`, `flann`, `photo`, `video`,
`calib3d`, `videoio`, `imgcodecs`, `objdetect`, `stitching`, `with_png`,
`with_tiff`, `with_webp`, `with_quirc`, `with_ffmpeg`, `with_openexr`,
`with_wayland`, `with_protobuf`, `with_flatbuffers`, and the four
`with_imgcodec_*`) still exists in the 4.14.0 recipe, so the profiles are
unchanged. Those options are not the recipe's defaults, so no prebuilt binary
matches and opencv is built from source on a cold cache; `install.py` already
passes `-b missing`. The upload/remove scripts still name opencv so the private
`slideio` remote can keep caching that build.

### ICU moved to 78.2 from conan center, and s390x support goes with it

**Modules:** `slideio-core` (links `icu::icu` PRIVATE), `slideio-dcm`
**Files:** `src/slideio/core/conanfile.txt`, `src/slideio/drivers/dcm/conanfile.py`,
`build-dependencies.sh`, `build-dependencies.ps1`

`icu/76.1@slideio/stable` becomes `icu/78.2`, the conan center recipe. The fork
is retired and `build-dependencies` no longer creates an ICU package.

**s390x builds are expected to fail.** This is a deliberate trade, not an
oversight. The fork carried two s390x fixes in `recipes/icu/all/conanfile.py`,
and upstream has only one of them. Upstream now picks the ICU data bundle
suffix -- `icudt78b.dat` against `icudt78l.dat` -- from `self.settings.arch`
against a big-endian set that includes `s390x`, which is strictly better than
the fork's `sys.byteorder` test because it also holds when cross-compiling.
What upstream still lacks is `s390x` in the `arch64` list that decides
`--with-library-bits`, so a native s390x build is configured 32-bit and fails
there. The `conan/Linux/s390x/` profiles are left in place; they are not
expected to produce a working build until upstream takes that one-line list
addition.

Nothing in slideio's own sources changes. `Tools::fromUnicode16`
(`src/slideio/core/tools/tools.cpp`) is the only ICU call site, and both things
it touches survive in 78.2: `UChar` is still an unguarded
`typedef char16_t`, and `UnicodeString(const char16_t*, int32_t)` is unchanged.
ICU is linked `PRIVATE` and statically (`icu/*:shared=False` in every profile),
so the versioned `icu_78` symbol namespace does not reach out-of-tree callers.
A consumer that links ICU itself, however, now shares a process with ICU 78
rather than 76.

One incidental gain: `shared=False` matches the recipe default, so conan center
serves a prebuilt ICU binary. The fork always had to be compiled, and ICU is a
slow build. `force=True` stays on the dcm driver's requirement, which is what
keeps dcmtk's own ICU from landing a second version in that graph.

### The NDPI libjpeg-turbo and libtiff forks are submodules, not conan packages

**Module:** `slideio-ndpi`
**Files:** `.gitmodules`, `extern/ndpi-libjpeg-turbo`, `extern/ndpi-tiff`,
`src/slideio/drivers/ndpi/CMakeLists.txt`,
`src/slideio/drivers/ndpi/conanfile.txt`, `cmake-scripts/ndpi-tiff-deps/`,
`install.py`, `build-dependencies.sh`, `build-dependencies.ps1`,
`auxfiles/upload-dependencies.sh`, `auxfiles/remove-dependencies.sh`

`ndpi-libjpeg-turbo/2.1.2@slideio/stable` and `ndpi-libtiff/4.3.0@slideio/stable`
are gone. The same sources now build in-tree from two submodules pinned at the
same tags the recipes fetched -- `extern/ndpi-libjpeg-turbo` at v2.1.2
(6bb4790) and `extern/ndpi-tiff` at v4.3.0 (d23311c). No slideio source file
changed and no exported signature changed.

**A clone now needs its submodules.** `git clone --recurse-submodules`, or
`git submodule update --init` before configuring. Missing directories stop the
configure with a FATAL_ERROR naming them rather than failing later on a header.
This is the same requirement jpegxrcodec introduced; there are three submodules
now, all under `extern/`.

**The two forks had to move together.** ndpi-libtiff required
ndpi-libjpeg-turbo (`recipes/ndpi-libtiff/all/conanfile.py:63`) and re-exported
it, so dropping only the jpeg package would have pulled conan's copy straight
back through `NDPITIFF::NDPITIFF` and put two libjpeg-turbo builds in one
driver. The driver calls `jpeglib.h` directly and so does libtiff, and the fork
is built `WITH_JPEG8` and `WITH_MEM_SRCDST`, both of which change the size of
`jpeg_decompress_struct`. That disagreement surfaces at runtime as libtiff's
"JPEG parameter struct mismatch", not as a link error.

**`install.py` no longer force-builds ndpi-libtiff.** The `-b ndpi-libtiff/*`
entry existed because a prebuilt ndpi-libtiff recorded its jpeg dependency by
version only, so conan considered a binary compiled against a differently
configured libjpeg-turbo still valid. With both built in-tree from one source
tree there is no second configuration to disagree with, and `-b missing` is
enough again.

**Out-of-tree build scripts** that referenced either package -- creating them
from the conan-center-index fork, or uploading them to the `slideio` remote --
should drop those entries. `build-dependencies` and the auxfiles scripts already
have.

Two behaviours worth knowing. The in-tree jpeg builds without SIMD unless NASM
is on PATH, where the published conan binary may have had it; this is a decode
speed difference in the NDPI driver only, not a correctness one, and
`REQUIRE_SIMD` is left at its default so a missing NASM degrades rather than
fails. And the codec set is pinned to what the recipe configured -- zlib,
libdeflate, lzma, jbig, zstd, webp and the C++ API on, lerc and jpeg12 off --
rather than left to libtiff's autodetection. (jbig has since been turned off
again, in every libtiff slideio builds; see the CHANGELOG entry "jbig-kit is
no longer linked".)

### pole is a submodule, not a conan package

**Modules:** `slideio-zvi`
**Files:** `.gitmodules`, `extern/pole`, `CMakeLists.txt`,
`src/slideio/drivers/zvi/CMakeLists.txt`,
`src/slideio/drivers/zvi/conanfile.txt`, `src/tests/main/CMakeLists.txt`,
`src/tests/main/conanfile.txt`, `build-dependencies.sh`,
`build-dependencies.ps1`, `auxfiles/upload-dependencies.sh`,
`auxfiles/remove-dependencies.sh`

`pole/1.0.4@slideio/stable` is gone. The same sources now build in-tree from
`extern/pole`, at 3e64e5a -- the v1.0.4 tag the recipe cloned (5f7963f) plus
three fixes for warnings that tag builds with, none of which change behaviour.
No slideio source file changed and no exported signature changed: the zvi
driver still includes `<pole/polepp.hpp>` and `<pole/storage.hpp>`, and pole is
still a static archive hidden inside `slideio-zvi` by
`HIDE_THIRD_PARTY_SYMBOLS`.

**The target is now `pole`, not `pole::pole`,** and there is no
`find_package(pole)`. Two places linked it -- the zvi driver and the main test
suite -- and both changed. An out-of-tree CMake project that linked
`pole::pole` from the conan package is unaffected as long as it keeps using
that package; nothing in slideio's installed interface exposed pole.

**A clone now needs a fourth submodule.** `git clone --recurse-submodules`, or
`git submodule update --init` before configuring; a missing `extern/pole` stops
the configure with a FATAL_ERROR naming it. Plain `--init` is enough -- pole's
nested googletest submodule is only needed for its own tests, which the root
`CMakeLists.txt` forces off through the same `PACKAGE_TESTS` cache entry
jpegxrcodec uses.

**Out-of-tree build scripts** that created pole from the conan-center-index
fork, or uploaded it to the `slideio` remote, should drop those entries;
`build-dependencies` and the auxfiles scripts already have.

One implementation detail is worth knowing, because it is the only thing about
this that is not mechanical. pole publishes no include directory: its own
sources reach their headers by relative path, and the `<pole/...>` prefix every
consumer uses existed only because the recipe copied `includes/` into the
package as `include/pole`. The root `CMakeLists.txt` stages that same shape in
the build tree with `file(COPY)`. It is a configure-time copy, so a header
edited inside the submodule needs a re-configure to be picked up -- where the
package needed a rebuild and upload.

### pole gained a positional read path: new API, faster opens, slower reads

**Modules:** `slideio-zvi`, `extern/pole`
**Files:** `extern/pole` (submodule pointer `3e64e5a` → `4b49f49`),
`src/slideio/drivers/zvi/zviimageitem.cpp`, `zviutils.hpp`/`.cpp`,
`zviscene.hpp`

This is what made ZVI concurrent in the first entry above. It is recorded
separately because pole is a library in its own right, and an out-of-tree
consumer of the submodule sees three changes: a larger API, a much faster
open, and a slower single-threaded read.

**Exported API — additions only, no removals and no renames:**

| Added | Type | Note |
|---|---|---|
| `read_at(std::streamoff, char*, std::streamsize) const` | `ole::basic_stream` | positional read; touches neither `_pos` nor `_state` |
| `size() const` | `ole::basic_stream` | replaces `seek(0, std::ios::end); pos()` for learning a length |
| `stream() const` → `const ole::basic_stream&` | `ole::stream_path` | borrows without incrementing `_ref_count`; the non-`const` overload is unchanged |
| `read_at(unsigned long, unsigned char*, unsigned long) const` | `POLE::Stream` | what `basic_stream::read_at` forwards to |

`POLE::StreamImpl::read` gained a positional overload,
`read(size_t pos, unsigned char* data, std::streamsize maxlen, int* eof_report
= 0) const`, whose out-param is tri-state (not read / read without hitting the
end / clamped at the end). The existing cursor API — `seek`, `read`, `pos`,
`eof`, `fail` — is untouched and still works exactly as before.

**One layout break.** `POLE::StorageIO`'s four block loaders (`loadBigBlocks`,
`loadBigBlock`, `loadSmallBlocks`, `loadSmallBlock`) became `const`, and the
class gained two data members: a `PositionalFile*` and a `mutable std::mutex`.
Anything embedding a `StorageIO` **by value** sees a differently-sized object
and must be recompiled. Nothing in slideio does; the zvi driver reaches pole
only through `ole::compound_document`.

**No slideio signature changed.** `ZVIScene`, `ZVISlide` and `ZVIImageItem`
keep their interfaces; `ZVIUtils` gained a `ConstStreamKeeper` alongside the
existing `StreamKeeper`, which is unchanged.

**Opening a large compound document is much faster.** Two changes in pole's
directory walk — guarding a discarded `path()` call and giving `find_siblings`
an O(1) duplicate check — take `ole::compound_document` construction on a
1543-stream ZVI (`openslide/Zeiss-3-Mosaic.zvi`) from **1721 ms to ~138 ms**,
measured warm on both sides, and 139/140 ms when re-measured on the landed
code. A 315-stream file goes from 26 ms to 10 ms. Files with a hundred streams
or fewer were already at 0–3 ms and are unchanged. This part is pure gain and
needs nothing from a caller.

**A single read is now about 20% slower single-threaded.** This is the
behavioural cost, and it is real rather than noise. `loadBigBlocks` issues one
`ReadFile`-with-`OVERLAPPED` (or `pread`) per 512-byte block where the
`std::fstream` path it replaced was buffered — about 5600 syscalls for a 2.9 MB
item. Measured with one probe source and one set of flags against both pole
revisions, n=15 warm samples each, one warm-up discarded, same session,
reading `/Image/Item(0)/Contents` (2.9 MB) from the mosaic:

| pole | mean | median | range | throughput |
|---|---|---|---|---|
| `3e64e5a` (before) | 1.80 ms | ~1.76 ms | 1.72–1.99 ms | ~1540 MB/s |
| `4b49f49` (after) | 2.16 ms | ~2.12 ms | 2.06–2.37 ms | ~1280 MB/s |

The ranges do not overlap: +20% on time, −17% on throughput. In absolute terms
it is 0.36 ms per 2.9 MB tile, a second reader thread — which the removed mutex
made impossible — recovers it immediately, and on this file it is dwarfed by
the open-time win: 759 items × 0.36 ms is about 273 ms of extra read against
about 1583 ms saved on the open, so even a full-slide **single-threaded** read
of the mosaic is net faster than before. A caller reading one small region from
a small ZVI, single-threaded, sees the 20% without that offset. The identified
fix is coalescing runs of contiguous sectors into one positional read; it is
scoped out and recorded in `software-docs/TECH_DEBT.md` §21.

> **Superseded.** The coalescing landed — see *pole coalesces contiguous block
> runs into one read* below. A single read is no longer slower than the
> `std::fstream` path it replaced; it is about 7× faster than that path and
> 8× faster than the figure in the table above. Two details in this paragraph
> were also wrong and are corrected there: the per-block loop is in
> `StreamImpl::read`, not `loadBigBlocks`, and "5600 syscalls" assumed
> 512-byte sectors where the mosaic uses 4096 (705 reads).

**A new property consumers may rely on:** reads of one `ole::compound_document`
from several threads are now safe **through the positional API (`read_at` and
`size()`)**, provided the document was opened by filename. The cursor API
(`seek`/`read`/`getch`/`pos`/`eof`/`fail`) still mutates `StreamImpl::_pos`,
`_state`, `_cache_data`, `_cache_size` and `_cache_pos` on every call, per
stream, unsynchronised — a single stream must not be read through it from two
threads. The `StorageIO(std::iostream*)` constructor has no positional
equivalent and falls back to a mutexed `seekg`+`read`, so its behaviour is
preserved and unchanged. pole's **write** path — `saveBlock`, `flush`,
`delete_entry`, `StreamImpl::write` — still shares one `std::fstream` and is
still serialised.

A document opened by filename now holds **two** descriptors, not one: the
read/write `std::fstream` pole has always opened, plus the read-only
`PositionalFile`. Two per document, not two per thread. That pole opens
read/write at all is a pre-existing defect (`TECH_DEBT.md` §19) — it means a
read-only file or read-only media cannot be opened at all — and is why the
second descriptor was added alongside the first rather than replacing it.

See `software-docs/specs/2026-09-09-zvi-concurrent-reads-design.md`.

### pole coalesces contiguous block runs into one read

**Modules:** `extern/pole` (submodule pointer bumped)
**Files:** `extern/pole/sources/pole/detail/stream.cpp`,
`sources/pole/detail/storage.cpp`, `sources/pole/pole.cpp`, and the matching
headers

`StreamImpl::read` read a stream one block at a time: one `loadBigBlock` per
block, each wrapping the block number in a fresh one-element `std::vector`,
reading into a scratch buffer, and copying out. It now walks runs of
consecutively numbered blocks and issues one positional read per run, straight
into the caller's buffer.

Measured on `/Image/Item(0)/Contents` (2.75 MB) of
`zvi/openslide/Zeiss-3-Mosaic.zvi`, n=15 warm samples, one warm-up discarded,
same session and same probe for both rows:

| | positional reads | mean | median | throughput |
|---|---|---|---|---|
| before | 705 | 2.09 ms | 2.07 ms | 1317 MB/s |
| after | **1** | **0.25 ms** | 0.24 ms | **11172 MB/s** |

That is 8× faster than the per-block path and about 7× faster than the
`std::fstream` path that preceded it, so the regression recorded above is not
merely recovered. Two effects compound: the syscalls, and the removal of a
full second copy of the stream — the old loop bounced every block through a
scratch buffer. The old path also over-read, requesting 2887680 bytes to
deliver 2887364, because it always asked for a whole final block.

Chains are not always contiguous and the fix does not assume they are: a run
boundary simply costs another read. Every ZVI image item measured — five files
from 2.8 MB to 2.0 GB — is a single run, while the mosaic's 19838-byte
`/Image/Contents` takes four.

**Exported API — one addition, no removals, no renames, no signature changes:**

| Added | Type | Note |
|---|---|---|
| `read_calls() const` | `ole::basic_stream`, `POLE::Stream`, `POLE::StreamImpl`, `POLE::StorageIO`, `POLE::PositionalFile` | positional reads issued so far; 0 for a document opened over an `iostream` |
| `loadBigBlockRun(...)` | `POLE::StorageIO` | one read over a run of consecutive blocks |

`read_calls()` exists so that "a contiguous stream costs one read, not one per
block" is assertable. Reading block by block and reading whole return the same
bytes, so the syscall count is the only observable difference between the two,
and without it the regression would be invisible to every test in the suite.
It is a relaxed atomic counter and carries no ordering guarantee.

`PositionalFile` gained a member, so its size changed. It is an internal
detail of `StorageIO` — never allocated or embedded by a consumer — but an
out-of-tree build must recompile rather than relink.

Three tests in `tests/test_storage.cpp` cover it: the call-count bound, a
whole-read against a block-at-a-time read of the same stream, and a sweep of
offsets and lengths either side of both 512- and 4096-byte boundaries.

### pole stops re-reading a container block per small block

**Modules:** `extern/pole` (submodule pointer bumped)
**Files:** `extern/pole/sources/pole/detail/stream.cpp`,
`sources/pole/detail/storage.cpp`, and the matching headers

The same shape as the entry above, on the other read path. Streams under the
header's small-stream threshold are stored as small blocks packed inside the
big blocks of the small-block container stream. `StreamImpl::read` called
`loadSmallBlock` once per small block; each re-entered `loadSmallBlocks` with a
one-element chain and loaded the containing big block afresh, so consecutive
small blocks sharing a big block re-read that block once each.

It now makes one call, `StorageIO::loadSmallBlockRun`, which keeps the big
block it last loaded and reloads only when the run crosses into a different
one.

Measured with `read_calls()` on `/Image/Contents` of `Zeiss-1-Merged.zvi`, 390
bytes: **7 positional reads become 3.** Three rather than one because this
stream's seven 64-byte small blocks are 39..44 and 75, which fall in three
distinct container big blocks — 4, 5 and 9. Three is what the stream actually
touches; the old code's seven was one read per small block.

Smaller in absolute terms than the big-block fix, and it does not change
throughput on any pixel path — a small stream is under 4096 bytes by
definition. What it removes is a per-small-stream cost paid at open time, on a
document that may hold thousands of them.

**Exported API — one addition, no removals, no renames, no signature changes:**

| Added | Type | Note |
|---|---|---|
| `loadSmallBlockRun(...)` | `POLE::StorageIO` | one pass over a small-block chain, caching the container block |

`loadSmallBlock` and `loadSmallBlocks` are unchanged and still exported; nothing
that called them has to move.

Not done, and deliberately: the container's own big blocks are not coalesced
when two of them are adjacent in the file. For this fixture that would turn 3
reads into 2, on a stream of under 4096 bytes. It needs `loadBigBlockRun` on
the container chain and is not worth the code until something measures it.

Two tests in `tests/test_storage.cpp`: the call-count bound, which fails on the
old code at 7 against a bound of 3, and a sweep reading every offset in the
stream at five lengths against a whole-stream reference.

### ZVI parses metadata from a buffer, not field by field off the file

**Module:** `slideio-zvi` (exported: the `ZVIUtils` parser functions and
`StreamKeeper`)
**Files:** `src/slideio/drivers/zvi/zviutils.hpp`/`.cpp`

The init-time parsers walked a stream field by field — two bytes of type, then
a value — and pole's positional read path has no buffer beneath it, so each of
those reached the file. A nine-field parse cost 14 file reads. `ZVIUtils` now
reads a stream once into memory and parses from there.

**Measured:** end-to-end `openSlide` on `zvi/openslide/Zeiss-3-Mosaic.zvi`
(2.0 GB, 1543 items) goes from **~2750 ms to ~1130 ms**, a 2.4× speedup. The
same parse that cost 14 file reads now costs 3, which is the floor for that
particular stream — it is 390 bytes, and its small blocks sit in three distinct
container blocks.

**Source break — the parser signatures changed type.** Every `ZVIUtils` parser
took `ole::basic_stream&` and now takes `ZVIUtils::BufferedStream&`:

| Function | Was → is |
|---|---|
| `readAllTags`, `streamSize`, `bytesLeft`, `readExactly`, `skipItem`, `skipItems`, `readIntItem`, `readDoubleItem`, `readStringItem`, `readItem` | first parameter `ole::basic_stream&` → `ZVIUtils::BufferedStream&` |
| `StreamKeeper::operator ole::basic_stream&`, `operator->` | now yield `BufferedStream&` / `BufferedStream*` |

`StreamKeeper` holds the buffer, so call sites that went through it are
unchanged — that is why the driver itself needed no edits beyond `zviutils`.
A caller that built an `ole::basic_stream` and handed it to a parser directly
must wrap it: `ZVIUtils::BufferedStream buffered(stream);`. `StreamKeeper`
still resolves the path the same way and still claims the stream through the
non-`const` `stream()`, so nothing about stream ownership changed.

`ConstStreamKeeper` is untouched and still yields `const ole::basic_stream&`.
The pixel path reads whole tiles through it with one `read_at` and must keep
doing so — routing tiles through `BufferedStream` would copy each one an extra
time for nothing.

**New type.** `ZVIUtils::BufferedStream` reads a stream once in its constructor
and exposes the three operations the parsers use — `read`, `seek`, `pos` —
with pole's semantics preserved deliberately: `read` clamps to what is left and
advances by the count it returns, and `seek` refuses a target outside the
stream and leaves the position where it was. `skipExactly` depends on the
latter to catch a bogus skip length, so a looser `seek` would turn a detected
parse error into a silent misparse.

This fixes slideio's use of pole rather than pole itself;
`software-docs/TECH_DEBT.md` §26 stays open for the underlying absence of
buffering, which any other pole consumer would still meet.

### Transformed scenes can be read by level, and report a pyramid

**Module:** `slideio-transformer`
**Files:** `src/slideio/transformer/transformerscene.hpp`/`.cpp`

`TransformerScene` never populated `m_levels`, so a transformed scene reported
**0** zoom levels and any level-addressed read of one threw *"does not report
any zoom level and cannot be read by level"*. It now copies the origin's level
table and overrides `readResampledLevelBlockChannelsEx`. `TECH_DEBT.md` §11 is
closed by this.

**Behavioural break, in the direction of working.** Two observable changes for
existing callers:

| Was | Is |
|---|---|
| `getNumZoomLevels()` returned 0 on any transformed scene | returns the origin's level count |
| `readResampledLevelBlockChannels` / `readResampledLevel4DBlockChannels` (Python `read_block_from_level`) threw | reads |

Code that branched on `getNumZoomLevels() == 0` to detect "transformed scene",
or that caught the throw, sees different behaviour. No signature changed, and
no existing call that succeeded returns anything different.

**The semantic decision §11 asked for, made and recorded.** A transformation's
parameters are in the pixels of **the level being read**. A blur of radius 5
covers five level-2 pixels at level 2 — four times as much tissue as at level
0. The reasons, in order of weight:

1. It is what the library already does. `TransformerTools::computeInflatedRectParams`
   divides the inflation by the requested scale, so a scaled-down read has
   always applied the kernel at the output resolution. Defining levels the
   other way would make reading level 1 differ from reading at half scale.
2. The alternative — transform at level 0, then downsample — makes every level
   read fetch full-resolution data, which is what a pyramid exists to avoid.

`TransformerSceneLevels.aLevelReadAgreesWithTheEquivalentScaledRead` asserts
point 1 directly: a full read of level 1 is bit-identical to a half-scale read
of the whole scene.

**Why the base-class default was not enough.** `CVScene::readResampledLevelBlockChannelsEx`
converts the level rectangle to scene coordinates and reads through
`readResampledBlockChannelsEx`, leaving the origin to choose a level from the
resulting scale. That usually lands on the level the caller named, but the
level api exists to remove the "usually". The override asks the origin for the
level it was given, and inflates in level coordinates so the halo is clipped
against the level's bounds rather than the scene's.

Level geometry is copied from the origin verbatim: a transformation changes
what a pixel holds, never where it is, so sizes, scales and magnifications
carry over unchanged.

### The private conan remote is gone; everything comes from conan center

**Module:** build system
**Files:** `src/slideio/imagetools/conanfile.py`, `build-dependencies.sh`
(removed), `build-dependencies.ps1` (removed), `auxfiles/upload-dependencies.sh`
(removed), `auxfiles/remove-dependencies.sh` (removed),
`.github/workflows/build-validation.yml`,
`.github/workflows/docker-manylinux_2_28_x86_64.yml`, all four `docker/*/Dockerfile`,
`docker-build-linux.sh`

Nothing in the build reaches for the `slideio` conan remote or the
conan-center-index fork any more. `conan install -b missing` against conan
center resolves all 34 conanfiles, so a fresh machine, a CI job and a container
each need no credentials and no bootstrap step.

**`jxrlib/cci.20260102` becomes `jxrlib/cci.20170615`.** That was the last
package that existed only on the private remote, and it was not a different
library: the fork's recipe and conan center's current one
(`576979230d06d6cc445342b2731b517f`) have byte-identical `conanfile.py`, the
same source tarball, the same sha256 and the same
`0001-missing-declarations.patch`. The version was a rename, so the same code
compiles. `force=True` went with it -- freeimage/3.18.0 requires exactly
`cci.20170615`, so there is no longer a conflict to override, and the
imagetools recipe simply requires it directly for its `jxrlib::jxrlib` target.

**Four scripts were removed,** having nothing left to do. `build-dependencies.sh`
and `build-dependencies.ps1` created packages from the conan-center-index fork;
`auxfiles/upload-dependencies.sh` and `auxfiles/remove-dependencies.sh`
published them to, and removed them from, the `slideio` remote. An out-of-tree
script that called any of them should drop the call rather than replace it. The
three CI jobs lose their `CONAN_INDEX_HOME`, fork-clone and
"Build custom dependencies" steps, and their conan caches are now keyed on the
conanfiles alone rather than on a fork commit.

**Containers no longer take conan credentials.** The `CONAN_LOGIN_USERNAME`,
`CONAN_PASSWORD` and `CONAN_SERVER_URL` build args are gone from all four
Dockerfiles, from `docker-build-linux.sh` and from the manylinux image
workflow, along with the `conan upload -c "*" -r slideio` step that populated
the remote. Anything that built these images by passing those args should stop.

Note for anyone rebuilding a manylinux image: those two Dockerfiles were
already stale before this change -- they clone slideio at a pinned old tag and
run `bash ./conan.sh`, which no longer exists in the repository.

**Custom conan profiles need one addition.** conan center has no jxrlib binary
for the compilers this project pins -- it ships gcc 11 and 13, apple-clang 13,
and no Debug build of any of them -- so jxrlib is now compiled from source on
Linux and macOS where the private remote used to serve a prebuilt one. It is
2010-era C, and GCC 14 and recent clang turned several of the warnings it trips
into errors by default; a build fails in `jxrtestlib/JXRTest.c` with
"passing argument 2 of 'GetTestDecodeIID' from incompatible pointer type". Every
profile under `conan/Linux/` and `conan/OSX/` now carries a `[conf]` section
demoting those diagnostics for that one package:

```
[conf]
jxrlib/*:tools.build:cflags=["-Wno-error=incompatible-pointer-types", ...]
```

`-Wno-error` rather than `-Wno-`, so the diagnostics stay visible, and scoped to
`jxrlib/*`, so nothing else loses them. Nothing slideio links is affected: the
recipe packages `jxrglue` and `jpegxr`, and the code that fails to compile is
the test library built beside them. An out-of-tree profile that does not copy
this will hit the failure on any Linux or macOS toolchain new enough to enforce
those errors.

### TransformerScene now reports its origin scene's concurrency

`TransformerScene::supportsConcurrentReads()` previously inherited `CVScene`'s
`false`, so wrapping any scene in a transform silently serialised its reads --
an SVS scene that read concurrently stopped doing so. It now forwards the origin
scene's value.

Callers that relied on reads of a transformed scene being mutually exclusive in
order to protect their own state must take their own lock. This is the same
contract `Scene` already documents for driver scenes.

Evidence was repeated multi-threaded stress runs
(`applyIsSafeFromSeveralThreads` in `slideio_tests`,
`concurrentReadsOfAManagedSceneAgree` here), not a ThreadSanitizer run, because
MSVC has no TSan and there was then no Linux build on this machine.

**The sanitizer run has since happened (2026-09-29), and this is the one place
it did not come back clean.** `slideio_transformer_tests` passed all four of its
concurrency tests while ThreadSanitizer reported **four data races** -- on the
reference count of a `shared_ptr<cv::ParallelJob>` inside OpenCV's thread pool,
reached from `TransformerScene::applyChain` calling `cv::parallel_for_` from two
threads at once. Both `TransformedSceneReadLock` tests are affected. The races
are in OpenCV's code rather than slideio's, and no test has failed because of
them, but a caller reading one transformed scene from several threads is the
situation that provokes them. `TECH_DEBT.md` §29 has the detail and states
plainly what is not yet known: whether this is a genuine OpenCV defect, a benign
pattern, or an artifact of how OpenCV was built for that run.

The ten driver scenes this section's forwarding exposes were clean in the same
pass, so the concurrency being forwarded is sound; what is unresolved sits above
it, in the transformation chain.

### `CVScene` gains a second virtual method, `readSerialisationMutex()`

**Module:** `slideio-core` (exported)
**File:** `src/slideio/core/cvscene.hpp`

`CVScene::readSerialisationMutex()` was added as a protected virtual, alongside
a protected static `serialisationMutexOf()`. It answers which mutex serialises a
given scene's block reads; `lockIfSerialised()` now asks it instead of taking
`m_readBlockMutex` directly. A scene that wraps another overrides it to return
the wrapped scene's mutex, so the whole wrap chain contends on one lock --
`TransformerScene` is the only such scene in the tree and does exactly that.

As with `readResampledLevelBlockChannelsEx` in 2.9.0, adding a virtual changes
the vtable layout of `CVScene` and of every class deriving from it. This is a
binary incompatibility: an out-of-tree driver or an application linked against
an earlier 2.10.0 build must be recompiled. Source compatibility is unaffected
-- no existing signature or documented behaviour changed, `m_readBlockMutex` is
still a protected member, and the new virtual carries a working default, so a
driver that does not override it continues to build and to lock exactly as
before.

The Python bindings (separate `slideio-python` repository) must be rebuilt.

An out-of-tree scene that wraps another scene should override it. Three rules
come with doing so. It must forward `supportsConcurrentReads()` to the origin as
well -- `lockIfSerialised()` consults the *wrapper's* value, so a wrapper
reporting `true` over a non-concurrent origin takes no lock at all and then
reads the origin unlocked from several threads, which is the hazard this change
closes. It must read its origin through the origin's `*Ex` variants and never
the origin's public entry points, which would re-enter the non-recursive mutex
and deadlock. And it must keep the origin alive for its own lifetime, since it
is handing out a reference to the origin's member.

### `TransformationEx::bindToSource` takes the state it will receive, not the origin scene

The virtual is now

```cpp
virtual std::shared_ptr<TransformationEx> bindToSource(
    const CVScene& source, const std::vector<DataType>& channelDataTypes,
    const ColorProfile& sourceProfile) const;
```

and `TransformerScene`'s constructor binds and accumulates in one loop, so each
transformation in a chain is validated against what the transformations before
it produce. Previously every element was bound against the origin scene, which
made bind-time validation vacuous under composition:
`transformSceneEx(scene, [ColorTransformation(GRAY), ColorManagement()])` bound
happily against three origin channels and then threw from inside
`IccTransform::apply` on the first tile -- the several-thousand-tiles-later
failure bind-time validation exists to prevent.

`bindToSource` was introduced earlier on this same branch and has never shipped
in a release, so no out-of-tree override can exist yet. Anything overriding it
in a working tree must add the two parameters and validate against them.

### `IccTransform::apply` rejects a non-continuous output array

It already rejected a non-continuous input; it now rejects a non-continuous
destination for the same reason. `cv::OutputArray::create` is a no-op when the
bound array already matches in size and type, so a caller that bound a strided
ROI previously had `cmsDoTransform` write `rows*cols*3` contiguous samples into
it, trampling the row gaps. Every in-tree caller passes a fresh `cv::Mat` and is
unaffected.

### The ICC enums no longer export their members into the Python extension namespace

`ColorTarget`, `ColorProfileSource`, `RenderingIntent`, `IccColorSpace` and
`MissingProfilePolicy` dropped `export_values()`. They had put bare `GRAY`,
`RGB`, `XYZ`, `LAB` and friends into the `slideiopybind` module namespace, in
two cases silently rebinding names the pre-existing `ColorSpace` enum had
already put there -- a bare `XYZ` meant `ColorTarget.XYZ`, not
`ColorSpace.XYZ`. Use `slideio.ColorTarget.XYZ` and the like; the `slideio`
package itself never re-exported the bare names, so only code reaching into
`slideio.core.libs.slideiopybind` directly is affected.

## v2.9.0

### `TIFFKeeper` is now move-only

**Module:** `slideio-imagetools` (exported: `SLIDEIO_IMAGETOOLS_EXPORTS`)
**File:** `src/slideio/imagetools/tiffkeeper.hpp`

Removed:

- The copy constructor and copy assignment operator (`= delete`).
- `operator libtiff::TIFF*()` (implicit conversion to the raw handle).
- `operator=(libtiff::TIFF*)`.
- The `TIFFKeeperPtr` macro. It is now a namespace-scoped
  `using TIFFKeeperPtr = std::shared_ptr<TIFFKeeper>;` inside `namespace slideio`.

Changed:

- Both constructors (`TIFFKeeper(libtiff::TIFF*)` and
  `TIFFKeeper(const std::string&, bool)`) are now `explicit`.
- A move constructor and move assignment operator were added.

Migration for callers:

- Anywhere a `libtiff::TIFF*` was expected and a `TIFFKeeper` was passed
  implicitly, call `.getHandle()` explicitly.
- Anywhere a raw handle was assigned into a keeper with `operator=`, call
  `.reset(handle)` instead. `reset()` closes the handle the keeper already
  holds before taking the new one; the old `operator=` did not, and leaked.
- Anywhere a `TIFFKeeper` was copied, restructure to move it (`std::move`) or
  hold it through a `shared_ptr`/`unique_ptr` instead.

This is a source-breaking change to an exported class. The SlideIO Python
bindings live in a separate repository and were **not** checked as part of
this work — anyone maintaining that repository, or any other out-of-tree
consumer of `slideio-imagetools`, needs to check for direct use of the
removed members before building against this branch.

See `software-docs/specs/2026-08-15-tiffkeeper-ownership-design.md` and
`software-docs/TECH_DEBT.md` §1 for the full rationale.

### `Tools::isXml` was removed

**Module:** `slideio-core` (exported)

`Tools::isXml` was added during Philips TIFF format-detection work to test
whether a string looked like XML. It was never adopted: the intended caller
would have had to parse the document to decide whether to call it, and could
not afford a second parse of an 844 KB description just to answer that
question. It had no caller anywhere in this repository at the time of
removal. Any out-of-tree code calling `Tools::isXml` will need to inline an
equivalent check or drop the dependency.

### `CVScene` gains a virtual method

**Module:** `slideio-core` (exported)
**File:** `src/slideio/core/cvscene.hpp`

`CVScene::readResampledLevelBlockChannelsEx` was added as a virtual method,
which changes the vtable layout of `CVScene` and of every class deriving from
it. This is a binary incompatibility: an out-of-tree driver or an application
linked against slideio 2.8.x must be recompiled against 2.9.0. Source
compatibility is unaffected — no existing signature, default argument or
documented behaviour changed, and the new method carries a working default
implementation, so a driver that does not override it continues to build and
to read correctly.

The Python bindings (separate `slideio-python` repository) must be rebuilt
against 2.9.0. The version appears in `conanfile.txt`,
`build-dependencies.ps1` and `conan.sh` of that repository, and all three
must move together.
