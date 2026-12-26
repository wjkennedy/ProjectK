# Shape recognition in the eMate image

Static ARM analysis of `assets/emate300.rom`, SHA-256
`5d374ee71773fec7830f02540ff0be49dc747e458359b5ba81266fb88a872635`.
The SH identifiers below are local evidence labels. Code offsets are hexadecimal
file offsets unless marked VA. This pass traces compiled branches. It does
not establish which branches ran during a particular drawing.

## SH1 · Mapping the code

The addresses in `vendor/Einstein/_Data_/demangled_symbols.txt` belong to a
different layout. Names below are inferred by matching function spacing,
entry instructions, call targets and argument use. Of 85 symbol addresses
in [0x210000, 0x217400), 70 land on an ARM stack push after subtracting
0x1cdb8. The preceding instruction typically copies SP to IP, so subtract
**0x1cdbc** for the corresponding entry. This translation is local. For
example, the circle and ellipse helpers below use 0x1e0a0 instead.

The code calls virtual jump slots. For example, the call at 0x1f468c goes
to VA 0x1b4a500. The branch at ROM offset 0xc500 decoded at that VA goes
to 0x1f54c0, exactly where the first translation predicts FindKeyPoints.
Use the following from the workspace root to reproduce selected links
without a disassembler. The physical pages here are inferred from coherent
branch destinations. Do not apply this mapping globally.

```python
from pathlib import Path
rom = Path("assets/emate300.rom").read_bytes()
def branch(offset, pc, opcode):
    word = int.from_bytes(rom[offset:offset+4], "big")
    assert word >> 24 == opcode
    displacement = ((word & 0xffffff) ^ 0x800000) - 0x800000
    return pc + 8 + 4 * displacement

for site, slot, expected in [
    (0x1f9244, 0xc4b8, 0x1f3aa4), (0x1f3ad0, 0xc4d4, 0x1f45cc),
    (0x1f3b00, 0xbde8, 0x1dc9a0), (0x1f4608, 0xe96c, 0x309ea8),
    (0x1f468c, 0xc500, 0x1f54c0), (0x1f46e0, 0xc598, 0x205140),
    (0x1f4720, 0xc42c, 0x1f2d2c), (0x1f4738, 0xc494, 0x2074c0),
    (0x1f4774, 0xc4f8, 0x1f8b48), (0x1f8c3c, 0xc64c, 0x202ef8),
    (0x1f8c9c, 0xc650, 0x203244), (0x1f4868, 0xc53c, 0x1f4f44),
]:
    va = branch(site, site, 0xeb)
    assert branch(slot, va, 0xea) == expected
assert branch(0xbf44, branch(0x1dc9bc, 0x1dc9bc, 0xea), 0xea) == 0xb9f98
```

## SH2 · Grouping and closure

`TGeneralShapeDomain::Group` (0x1f9218) calls CheckClosed at 0x1f9244.
Other paths extract endpoints, test connectivity, consult contextual units
and check points against existing shapes and circles (0x1f929c–0x1f9508).
A single pen-up therefore provides insufficient evidence of a finished shape.

CheckClosed (0x1f3aa4) rejects point counts below the word at
0x0c104c88 + 0x64. It reads samples 0 and count−1 and returns true only
when their approximate distance is **strictly less** than CloseDelta.
CloseDelta (0x1f45cc) divides the larger bounding-box span by five
(signed division helper 0x309ea8), then clamps between globals +0x34
and +0x30. The distance helper at 0x1dc9a0 subtracts coordinates and
tail-calls 0xb9f98. Its symmetric integer approximation, expressed for
non-overflowing positive magnitudes in 16.16 units, is

```python
def endpoint_distance(dx, dy):
    a, b = sorted((abs(dx), abs(dy)), reverse=True)
    if b < (a >> 1):
        return a + (b >> 2) - (b >> 7) - (b >> 8) - (b >> 9)
    return a - (a >> 3) - (a >> 5) - (a >> 6) + (b >> 1) + (b >> 4) + (b >> 5)
```

CheckScreenGlobals (0x1f3814) derives a scale from two display fields
averaged and divided by 72. The fixed-point product stores at 0x1f3918
and 0x1f3928 set the bounds to 20 and 5 times that scale, respectively.
The scale appears to represent display resolution. The count gate is
separately derived at 0x1f3a1c–0x1f3a70. Its live value is unverified.
For testing with unit scale and a 50-unit span, an axial gap of 9 passes
the distance test and a gap of 10 fails. Closure alone does not identify
a circle.

## SH3 · Classification and output

| Inferred function | Evidence in this ROM |
| --- | --- |
| Classify, 0x1f4634 | Initializes a numeric field to 10000, calls FindKeyPoints, branches on a type code. The optional equation path calls FindEquations, SolveEquations and PlugNewVals at 0x1f46e0, 0x1f4720 and 0x1f4738. |
| FindKeyPoints, 0x1f54c0 | Reads stroke points, calls RLineOut at 0x1f586c, Collapser at 0x1f5920, FindCubic1 at 0x1f5964, Connect at 0x1f5b00, FindInflection at 0x1f5d94 and MeetEnds at 0x1f6080 on different paths. |
| FindEllipses, 0x1f8b48 | Tests IsCircle at 0x1f8c3c first. Its successful branch writes type 0 and skips IsEllipse. On failure, IsEllipse at 0x1f8c9c can lead to a type 1 write after an additional normalized discrepancy check in [0, 0x5000] (0 to 0.3125 in 16.16). Later checks can still reject the candidate. |
| Classify, 0x1f47d8–0x1f48b4 | If the unsigned field is below 300 and type differs from 4, replaces it with 10000. Dispatches three values via slots +0x9c, +0xa0, +0xa4. Conditional postprocessing includes SnapPtToLC or GlobalTrends. Score polarity and the remaining type names are unverified. |
| GetGSAsStroke, 0x1f9a70 | Calls GetEllipseAsStroke at 0x1f9ab0 on one path. Another uses point cleanup, CurvePts and AddPoint. This supports keeping original strokes separate from fitted output. |

**Implication for K.** Preserve stroke boundaries, raw sample order, coordinate
scale and recent neighboring geometry. Offer an editable fit separately from
raw ink. To check parity, vary only endpoint gap, sample count or nearby
geometry in matched replay pairs. The precise grouping timeout, complete
curve solver, runtime configuration and final arbitration remain unresolved.
