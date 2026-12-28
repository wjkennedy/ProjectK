# Project K pen input research

The broader ROM reconstruction pass is documented in
[rom-re.md](rom-re.md). It maps the input, dock, palette, cursor, recognition,
card, store, and package seams that the Xorg desktop should expose as services.

The first decision is what the focused field accepts. In the saved samples,
the handwritten “o” passes the same endpoint test as the circle. A desktop
that turns every closed stroke into geometry would corrupt text.

Run `make check-ink` in Project K to test the C module against the included pen samples.

Run `make -C wm check-recognition` from the workspace root. This local
research target requires Ruby, Python 3, a C11 compiler, the existing ROM,
Einstein symbols and recordings. The desktop build does not run these probes.
[ink.h](ink.h) and [ink.c](ink.c) are portable C and require no ROM.
They implement the preset table, a timed stroke representation and the closure
gate. [shape.c](shape.c) implements K's shape recognizer. It uses
the recovered closure test at unit scale with a four-sample gate for
boxes, ellipses and polygons. A separate circle fit runs first on near-round
strokes. It uses angular coverage, radial error, elongation and sharp turns
to distinguish a loop with a gap or short overlap from an open arc or box.
This exception to the endpoint gate is specific to K. The fitter resamples
at equal distances for straight-line regression, side support and curve fitting. Polygon simplification preserves the source corners.
Tilted near-rectangles are projected onto perpendicular axes.

### Grouping and alignment in K

The grouping, fitting and snapping thresholds below are K design choices.
They have not been recovered from the Rosetta implementation.

- `k_join` orders up to six open strokes by endpoint proximity and reverses
  traversal when needed. The pen-up to pen-down limit is 1,400 ms. Joins
  must be closer than 16% of the longest chord, clamped to 6–18 pixels.
  The combined loop goes through the same single-stroke classifier.
- Notes keeps the original sample ranges and separate visible stroke indices.
  One undo restores the pieces. Undo, tool changes and focus loss clear the
  pending group. The SVG has no timing dependency.
- `k_align` uses similarly sized neighbors to suggest dimensions and a shared
  centerline. `k_connect` uses endpoint, corner and midpoint targets within
  eight pixels. Notes looks back up to 16 fitted objects and stops at an eraser.
- Regression S1 checks equal 88-unit spans and common vertical bounds for the
  recorded pair. With a two-pixel pen this targets the observed 90-pixel size.
  The fitted centers still differ from the recording by about one to two
  pixels. This does not establish exact raster parity.

Run `python3 recognition/noise.py` in the project directory for 900 synthetic
traces. Each has 49 samples with Gaussian jitter of 1.6 pixels per axis.
The test checks output classes, including rejection of double loops, figure
eights and zigzags. It does not estimate accuracy on real handwriting.
`make check` also exercises multi-stroke grouping, undo, alignment and SVG
round trips through the live X11 Notes application.

## Evidence and scope

The local labels below refer to [trace.rb](trace.rb), [the ARM shape
trace](shapes.md) and [the captured LCD frames](captures.md). The firmware
scanner requires Linux and Binwalk and was unavailable on this Mac. There
were no retained REA records for this image. These findings use the existing
Newton object reader, big-endian ARM disassembly and saved Einstein runs.
The script checks SHA-256 before following any addresses. All numeric code
locations below are hexadecimal file offsets except virtual addresses (VA).

### R1 · Input modes, observed in frames

At 433c10 through 433ec8, seven picker frames share map 433898. Following
each commands frame yields three independent recState flags (1a true, 02 nil)
and recSettings. The picker in H1 exposes a subset. The ink flag is a
recognizer setting. Sketches still draws raw ink with all flags off.

| Preset | Text | Shapes | Ink | Text setting |
|---|---|---|---|---|
| Text | yes | no | yes | default |
| Numbers | yes | no | yes | numbersCursiveOption |
| Letter-by-letter | yes | no | yes | lettersCursiveOption |
| Ink Text | no | no | yes | default |
| Text & Shapes | yes | yes | yes | default |
| Shapes | no | yes | no | default |
| Sketches | no | no | no | default |

### R2 · Explicit recognition entry, observed instructions

The global frame at 55e22c binds Recognize to frame 55b188 with three
arguments. The raw funcPtr word is VA 01ab0838. The jump at 7838 decoded
at that VA reaches 361cc. The wrapper dereferences the third argument,
compares it to nil and passes 0 or 1 in r2. It moves the first two arguments
into r0 and r1, then branches at 361f0 via VA 01ab8c00 to 35cdc.
The precise meaning of the Boolean is unresolved.

The same global table exposes PointsArrayToStroke, MakeStrokeBundle,
RecognizePara and RecognizePoly. At 35dec–35e48 the native routine checks
a value against the strokeBundle symbol, then on another path checks ink.
The symbols resolve through two indirections from 35dac and 35db0. The
calls point to separate converters at 1912f8 and 1911a4. This supports a
common stroke representation. It does not prove that live Notes input
calls this explicit recognition entry.

### R3 · Handwriting classifier, strong static inference

Einstein's symbol file uses another layout. In the neighborhood of
RosettaClassify, subtracting 1219c from the reference addresses matches
27 of the 30 nearest function starts to an ARM mov ip,sp and push prologue.
The earlier Recognize wrapper instead has a 76c offset. The jump slots
checked in trace.rb independently land on the predicted function boundaries.
These translations only apply locally.

| eMate offset | Inferred role | Supporting instructions |
|---|---|---|
| 1a3a1c | Convert stroke for Rosetta | 1a3a84–1a3ab4 loops over input records advancing four bytes and writes two words per sample. Units and rounding remain open. |
| 1a3ac4 | TRosRecognizer::Classify | 1a3b10 calls VA 01b5295c, whose branch at c95c reaches 1a5e58. |
| 1a5e58 | RosettaClassify | Calls at 1a5ec4, 1a5efc and 1a5f24 resolve through cb20, c960 and cb1c to setup (1a5734), analysis (1a5b28) and cleanup (1a5974). There are conditional and error paths. |

To inspect these instructions, use the following command with the relevant
offset range from the workspace root.

```sh
arm-none-eabi-objdump -D -b binary -marm -EB --start-address=0x1a5e58 --stop-address=0x1a5f70 assets/emate300.rom
```

No execution trace yet connects R2 to R3, or R3 to the particular word in
H1. The character model, dictionary weights, alternative ranking and
text-versus-shape arbitration remain open. A useful next experiment is
to record entry counts at 1a3ac4, 1a5b28 and 1f4634 during matched replays
of the same loop in Text, Shapes and Text & Shapes. Vary only the delay
before the preceding stroke to isolate grouping.

### SH2 and H1 · Tested subset

[check.c](check.c) replays the input scripts into caller-owned sample
arrays. Unit scale and a three-sample minimum are test parameters, not
measured device settings. It checks the strict closure boundary, clamps,
diagonal distance, sample gate and stroke counts. S1 has 37 and 33 samples
in the two shape strokes. H1 has 42 samples across seven strokes. The
“o” is closed but the Text preset disables the shape path. H1's 19-frame
delay includes display updates. It is not a measured timeout.

## First target · Fast notetaking in Notes

Show ink immediately and let a writer keep going without waiting for recognition.
Keep strokes individually undoable even when several are saved together.
New notes store Markdown and SVG primitives without timing. A future Notes recognizer can take a timed, read-only bundle from the
live pen stream. Associate results with a document revision and stroke range.
Discard stale results after undo, editing or switching notes. Offer conversion
as one reversible action and retain the original ink if no candidate is accepted.

## Later design only · Input outside Notes

1. Start with an explicit pen pad beside the existing on-screen keyboard.
   Bind each bundle to the initiating focused client and field. Cancel
   pending delivery on focus loss or client destruction. Leave ordinary
   clicks, Alt dragging and password fields alone.
2. Preserve original points, timestamps, pen lifts and insertion anchor.
   Keep alternatives and fitted geometry separate so a correction can
   replace one result without destroying the ink. Keep this state in memory.
3. For K clients, let the field advertise accepted modes. Notes can use
   editable geometry and ink. Text-only clients can receive a confirmed
   string. Mixed mode needs an explicit fallback to original ink.
4. For other X11 clients, offer text via an input method or explicit paste.
   The current keyboard path in ematewm.c uses XTEST or XSendEvent. Some
   clients ignore synthetic keys, and keycodes cannot represent arbitrary
   Unicode. Do not send shapes as fake pointer drags or automatically
   submit terminal commands.
