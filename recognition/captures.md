# Notes recognition evidence

These are observations from two existing Einstein LCD recordings with the local eMate 300 image. Frame numbers start at zero within each file. The event scripts supply only pen input. No recognition engine was run again for this review.

## S1 · Sketches and Shapes

`tools/smile.txt` and `build/ink.1RH08R/smile.raw` (384 frames). The pairing follows the workspace recording log and matches the visible strokes and menu taps. The recording directory no longer contains a separate script copy for this take.

| Frames | Visible behavior |
| --- | --- |
| 12–92, 105 | A loop, two eyes and a mouth remain freehand in Sketches. |
| 136–152, 165 | A single zigzag crosses the face repeatedly. Both the face and the zigzag disappear. |
| 194–234 | The tool picker opens. A tap at (82,274) selects Shapes. |
| 254–291, 292 | A second loop uses the first loop's coordinates translated 36 pixels left. The irregular outline becomes a regular circle on the frame following pen-up. |
| 317–350, 351 | A slightly crooked quadrilateral becomes an axis-aligned square. Its upper and lower edges align with the circle. |

Inclusive bounds of newly darkened pixels change from (129,93)–(219,180) to (129,93)–(218,182) for the loop and from (236,99)–(311,175) to (230,93)–(319,182) for the quadrilateral. Both results span 90×90 pixels. Alignment and equal size are consistent with contextual snapping. This single pair cannot establish the underlying fitting or snapping rules.

## H1 · Text and correction

`tools/recognition.txt` matches `build/ink.1RH08R/session.txt` byte for byte. The corresponding `session.raw` contains 480 frames.

| Frames | Visible behavior |
| --- | --- |
| 34–70 | The picker shows Text, Ink Text, Shapes and Sketches. A tap at (79,241) selects Text. |
| 102–156 | Seven strokes form “Hello” near (180,208). Three strokes form the H. Pen-up frames are 107, 114, 121, 132, 139, 146 and 156. |
| 156–174, 175 | The handwritten image stays unchanged until frame 175. Ink disappears and “Hello” appears in type at the insertion point near the top left. The existing shapes stay in place. |
| 234–247 | Two taps at (28,51) open a correction picker with five text choices including “Hello” and “hello”, a rendering of the original ink and two buttons. |
| 285–299 | A tap at (30,63) selects “hello”. The text becomes lowercase. |

The recorder in `vendor/Einstein/app/TCLIApp.cpp` schedules input and samples the framebuffer at 24 Hz. It dispatches a frame's events before copying LCD memory. The observed intervals of 1 frame for shapes and 19 frames for text are about 42 ms and 792 ms respectively. They include scheduling and drawing. They do not measure internal timers or establish confidence thresholds, candidate scores, storage formats, general writing accuracy or behavior in other applications.

## Verification

From the workspace root, run `python3 wm/recognition/captures.py` to verify file hashes, measure bounds and compare unchanged frames. Supply a new directory as the sole argument to export selected lossless PGM frames for visual review. Each LCD byte stores two pixels, high nibble first, with 0 black and 15 white. The raw files are local research inputs and are unnecessary to run Project K.
