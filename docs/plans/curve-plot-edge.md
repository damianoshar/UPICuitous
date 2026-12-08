# The curve plot edge

The architecture note for R5.13. It describes the boundary R5.13 introduced -
the curve editors' unit-square mapping - as it is after that phase, not as it
is meant to be at the end of the refactoring.

> **R5.13 gave the curve editors one mapping.** The widgets, the plots'
> contents and the editors' gestures are still the editors'; what moved is the
> knowledge of *how a unit square maps onto a plot* - the forward mapping, its
> inverse and the freehand rule.

## The boundary

```
Source/CurvePlot.h    the mapping: a plot's rectangle, the forward x and y,
                      the inverse x and y, the top-based y, the freehand step
                      and the drag delta
        |
        |  the editors convert their own plot rectangle and ask for the
        |  mapping; they keep their plotting domains, their widgets and their
        |  gestures
        v
Source/AmpTableEditor.h       the amplitude tables: the unit square, the
                              freehand rule
Source/FreqTableEditor.h      the frequency table: the shared x and the
                              freehand rule, its own log y
Source/ChannelPanel.h         the mixer: the unit square, its own decimation
Source/EnvelopeEditor.h       the envelope inspector: the unit square, the
                              drag delta
Source/SequencePanel.h        the sequence panel: the shared x, its own lanes
Source/PerformanceView.h      the performance view: the shared x, its own
                              lanes
```

The review's R053 ("Consolidate reusable curve editor facilities") lists the
curve canvas and the point drag controller among the facilities that repeat.
R5.13 takes the first slice: the mapping between the unit square and the plot.

Five curve editors and the envelope inspector wrote it again:

```cpp
x = plot.x + clamp01 (n) * plot.width
y = plot.bottom - clamp01 (v) * plot.height
n = clamp01 ((px - plot.x) / max (1, plot.width))
v = clamp01 ((plot.bottom - py) / max (1, plot.height))
```

The amplitude tables and the frequency table also wrote the freehand rule
again: one sample per three pixels across, `3.0f / max (1, plot.width)`.

Nothing made the copies agree, and a new curve editor would have had to copy
the mapping a seventh time.

## The description

```cpp
namespace upic::curve_plot
{
    /** One plot's pixel rectangle. */
    struct Plot
    {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
    };

    /** The freehand rule's spacing, in pixels. */
    constexpr float kFreehandPx = 3.0f;

    /** A normalized position, kept on the unit square. */
    inline float clamp01 (float v);

    inline float xFor (const Plot& p, float n);
    inline float yFor (const Plot& p, float v);
    inline float normX (const Plot& p, float px);
    inline float normY (const Plot& p, float py);
    inline float normYTop (const Plot& p, float py);

    inline float freehandStep (const Plot& p);
    inline bool shouldAppend (const Plot& p, float lastX, float nextX);

    inline float deltaX (const Plot& p, float px, float fromPx);
    inline float deltaY (const Plot& p, float py, float fromPy);
}
```

The header holds no widget and no document, and it is free of JUCE: a plot is
four numbers and the mapping is arithmetic, so it can be checked without a
window. The editors convert their `juce::Rectangle<float>` into a `Plot` at
the boundary - a four-field brace - and keep their own plot rectangles.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the curve plot to the
checker's list is R8's business, and the suite pins the header instead.

## The contract

**The unit square.** The forward mapping puts a normalized value on the plot;
the inverse reads a pixel back. The y is measured up from the plot's bottom,
which is the way the editors have always drawn a gain or a position.

| the function | the rule | what it is |
|---|---|---|
| `xFor (p, n)` | `p.x + clamp01 (n) * p.width` | the pixel x of a position across |
| `yFor (p, v)` | `p.y + p.height - clamp01 (v) * p.height` | the pixel y of a value up from the bottom |
| `normX (p, px)` | `clamp01 ((px - p.x) / max (1, width))` | the position across of a pixel x |
| `normY (p, py)` | `clamp01 ((p.y + p.height - py) / max (1, height))` | the value up from the bottom of a pixel y |
| `normYTop (p, py)` | `clamp01 ((py - p.y) / max (1, height))` | the position down from the top of a pixel y |
| `freehandStep (p)` | `kFreehandPx / max (1, width)` | the smallest kept step across |
| `shouldAppend (p, a, b)` | `abs (b - a) >= freehandStep (p)` | whether a freehand sample is kept |
| `deltaX (p, px, from)` | `(px - from) / width` | a drag's distance across |
| `deltaY (p, py, from)` | `(from - py) / height` | a drag's distance up |

**The guards are the old ones.** The inverse divides by `max (1, width)` and
`max (1, height)`, so a zero-sized plot stays finite; the forward mapping
clamps on the unit square; the drag delta keeps its unguarded division, as the
envelope's drag always did. `normYTop` exists because the frequency table's y
is measured from the top - its axis is logarithmic - not because the unit
square is different.

**The editors keep their domains.** The frequency table asks for the shared x
and the freehand step, and keeps its log-frequency y. The sequence panel and
the performance view ask for the shared x and keep their page lanes. The mixer
does not use the freehand rule at all: it records every point and decimates at
the piece format's cap. The envelope's `toPixel` asks for the clamped mapping;
every point that reaches it has already been clamped by the codec or by an
edit.

## The binding

The amplitude tables and the mixer keep their local names as one-line
adapters, so every existing call site asks for the edge:

```cpp
float xFor (float x) const { return upic::curve_plot::xFor (curvePlot(), x); }
float yFor (float y) const { return upic::curve_plot::yFor (curvePlot(), y); }
```

The envelope's drag is the edge's delta:

```cpp
const float dx = upic::curve_plot::deltaX (curvePlot (plot), e.position.x, dragStartPos.x);
const float dy = upic::curve_plot::deltaY (curvePlot (plot), e.position.y, dragStartPos.y);
```

The frequency table's pointer reads both axes back, the x from the unit square
and the y from the top:

```cpp
const float nx = upic::curve_plot::normX (plot, p.x);
const float ny = upic::curve_plot::normYTop (plot, p.y);
```

The sequence's drag and the performance trail normalize their own time, then
ask the edge for the pixel:

```cpp
upic::curve_plot::normX (curvePlot (plot), e.position.x)
upic::curve_plot::xFor (curvePlot (plot), (float) (p.t - t0) / (t1 - t0))
```

The freehand rule is one call in the two editors that use it:

```cpp
if (dragPts.empty()
    || upic::curve_plot::shouldAppend (curvePlot(), dragPts.back().x, pt.x))
    dragPts.push_back (pt);
```

## The suite

`Source/SelfTests/SelfTestCurvePlot.cpp` is the mapping's contract: 18 checks were
written against the old code and 24 came with the move.

It paints each editor off-screen and reads the pixels - no window, no device
and no message loop. It takes each plot from the editor's own `plotRect()`
where that is public (the amplitude tables, the mixer, the frequency table and
the sequence panel) and reconstructs it from the layout rule where it is
private (the envelope inspector and the performance view).

It pins:

- the plot's frame at its corner;
- the curve passing through the unit square at the quarter and three-quarter
  positions;
- the amplitude tables' freehand count (one sample per three pixels) and the
  clamp past the plot's corner;
- the mixer adding the drag's points to the curve it started with;
- the envelope's pixel delta and its double-clicked point;
- the frequency table's line drag mapping back through the log axis;
- the sequence's points across the page and the performance trail across its
  plot.

The move added six checks that pin the edge against the old arithmetic: the
forward and inverse mappings over five plots (a real plot, the envelope's, a
one-pixel plot, a zero-sized plot and a fractional one), values outside the
unit square, the exact three-pixel boundary and the envelope's drag deltas.

The pixel probe reads one column, not a square: a curve is a function of x, so
a vertical error cannot slide along a shallow line. The suite has teeth - a
five-pixel shift makes all six curve checks fail, and a four-pixel freehand
step makes the amplitude sampling count fail (11 against 9).

## What is not covered yet

- **The plot rectangles are still the editors'.** The edge maps onto a plot;
  it does not decide where the plot is. The amplitude tables' list, the
  frequency table's title and buttons, the sequence's transport and the
  performance view's group list are the shells' layout, and they stay there.
- **R053 has more slices.** The point drag controller (the selection, the hit
  testing and the commands around a point) is still each editor's, and so is
  the curve canvas's look. R5.13 moved the mapping those slices share, not
  the slices themselves.
- **The canvas's look is still the editors'.** The overlay canvases fill
  `0xff14141a` and frame `0xff3a4a6a`; the envelope and the waveform use the
  inspector canvas (`0xff1e1e26` / `0xff34343f`). The same value can be two
  roles, and the theme registry (R055) owns them, not the mapping.
- **The log axis and the page lanes are plotting domains.** They are not the
  unit square, and they keep their own arithmetic. A future slice can give the
  lane mapping its own description if a second user appears.
