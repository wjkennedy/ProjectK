# The eMate arrow

The eMate ROM contains a Newton drawing toolbox. Its first tool is an arrow, followed by text, line and rectangle tools. The pointer in this manager uses the arrow's actual six-by-ten black pixels. There is no mask or hotspot field on the icon. The white one-pixel outline and tip hotspot are X11 choices, scaled together at 2×.

## Reproduce the extraction

Run from the repository root with the eMate ROM identified in [README.md](README.md).

```sh
ruby tools/views.rb 766570 7665a4 766620 766690 76664c 766780 766d4c 76702c
ruby -r ./tools/views.rb -e 'puts body(0x76664c)[16,40].unpack("N*").map { |r| "%02x" % (r >> 24) }.join(" ")'
```

| ROM offset | Observation |
| --- | --- |
| 0x766570 | Array of ten tool frames |
| 0x7665a4 | First frame has class 'arrow, an icon, MakeObject and canvasClickScript |
| 0x766620 | Icon references bits and bounds |
| 0x766690 | Bounds give width 6 and height 10 |
| 0x76664c | Bits object, 12-byte object header and 16-byte bitmap header |
| 0x766668 | Ten rows at four-byte intervals, MSB first |

The row bytes are `80 c0 e0 f0 f8 fc f0 b0 18 18`. These are the constants in [pointer.h](pointer.h). The neighboring tool frames and the UTF-16BE help text at 0x75e270 about tapping the Pointer tool support the drawing-tool interpretation. This is static ROM evidence from the local reader. REA's Linux-only firmware scanner was unavailable here. A search of symbols, UTF-16BE text and small uncompressed bitmap records did not establish a system-wide Newton mouse pointer or its runtime activation.

## X11 verification

On a private Xvfb display, an XFixesGetCursorImage probe compared every ARGB pixel with an independent expansion of the original ROM rows and outline. All 96 pixels at 1× and all 384 at 2× matched. Hotspots were (1,1) and (2,2), respectively. This checks X11 rendering of the adaptation. Applications that assign their own cursors can override the inherited root cursor.
