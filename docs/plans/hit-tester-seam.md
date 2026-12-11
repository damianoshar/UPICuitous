# The hit tester's public seam

The architecture note for R9.1. It describes the tree after the four
`ScoreEditor` hit-test forwards were removed.

> **R9.1 deleted the four forwarding methods.** `ScoreEditor::arcsNear()`,
> `pickArc()`, `pickZone()` and `zoneHandleAt()` were one-line forwards to the
> hit tester. The hit tester is now the editor's public seam: the tools, the
> editor's own gesture code and the self-test doors ask
> `ScoreEditor::hitTester()` directly. No answer changed.

## What moved

| before | after |
|---|---|
| `ScoreEditor::arcsNear(pos, maxD)` | `ScoreEditor::hitTester().arcsNear(pos, maxD)` |
| `ScoreEditor::pickArc(pos)` | `ScoreEditor::hitTester().pickArc(pos)` |
| `ScoreEditor::pickZone(pos)` | `ScoreEditor::hitTester().pickZone(pos)` |
| `ScoreEditor::zoneHandleAt(z, pos)` | `ScoreEditor::hitTester().zoneHandleAt(z, pos)` |

R5.3 extracted the bodies into `Source/ScoreHitTester.h` and kept the four
editor methods as its way in. R5.4 then had the tools call those methods, so
the forwards had two kinds of caller: the editor's own gesture code and
`ScoreEditingTools.h`. R9.1 removes the middle man.

## The seam

`ScoreEditor::hitTester()` was private; it is now public. It still builds a
value for every use, handing the hit tester the mapper, the page, the layer
and the touch's grab band. It reads them and writes nothing, so asking twice
gives the same answer.

The self-test doors stay. They are the suite's way in, and they now call the
hit tester directly:

```cpp
std::vector<int> ScoreEditor::arcsNearForTest (juce::Point<float> pos, float maxD) const
{
    return hitTester().arcsNear (pos, maxD);
}
```

## What stays

- the hit tester's answers, body for body: the 12-pixel grab band (20 for a
  touch), the nearest-first ordering, the layer rule, the 4-pixel slack on a
  zone's border, the topmost zone first and the eight handles;
- the editor's gesture: the selection, the marquee, the zone's drag, the
  erase and the tools;
- the doors and the suite.

## The proof

The characterization commit made `hitTester()` public and left every check
and every caller as it was; the suite stayed 4,267/4,267. The move then
rewired the callers and deleted the forwards; the suite is still
4,267/4,267, and the PASS log is compared line-for-line: all 4,267 check
names and their order are identical. The only textual differences are the
measured details in the brackets. The hit-test suite's own 34 checks - the
arcs, the band, the layer, the zones, the handles and the end-to-end click -
are unchanged.

## What is not covered

This removes a forwarding layer; it does not change the hit tester's
contract. Point-level hit testing is still absent (the review's R046 family
brings the tool that needs it), and the gesture's state and the selection's
rules still live in the canvas.

## Files

- `Source/ScoreEditor.h` - `hitTester()` is public; the four declarations
  are gone.
- `Source/ScoreEditor.cpp` - the four definitions are gone; the gesture and
  the doors call `hitTester()`.
- `Source/ScoreEditingTools.h` - the tools call `editor.hitTester()`.
- `Source/SelfTests/SelfTestScoreHitTest.cpp` - unchanged.
