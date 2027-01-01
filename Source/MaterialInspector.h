#pragma once

//==============================================================================
// R5.6 (the review's R048, section 28): the material inspector.
//
// The score canvas's material is one of five tabs - Osc, Sample, Live, PM,
// Bank - and each tab has its own controls in the material card. The review
// asks for the inspector to be decomposed:
//
//   "| `buildMaterialControls()`                                | MaterialInspector          |"
//   "| `buildPmControls()`                                      | PhaseModulationPanel       |"
//   "| `buildSampleControls()`                                  | SampleMaterialPanel        |"
//   "| `buildLiveInputControls()`                               | LiveInputPanel             |"
//   (section 28)
//
// This header is the inspector's description: which controls belong to which
// material, in which order, and what each material says about itself.
//
// It holds no widget and no document. The app binds the roles to its own
// controls (the app owns the widgets), and the layout asks the description
// what to draw and what to hide. The description is the one place where the
// material's contents are written down: before, the visibility rules and the
// card's cells were two separate lists that had to agree.
//
// The header is free of JUCE on purpose: the description is data, and the
// data can be checked without a window.

#include "InspectorCell.h"

#include <cstddef>
#include <vector>

namespace upic::material_inspector
{
    /** The five materials (the tabs above the canvas).
     *
     *  4 is not a material: GENDYN is mode 4 on the *host material*
     *  (`GuerreroHostMaterial.mode`, Source/GuerreroImport.h:36) and never on an
     *  arc, and the engine has no mode-4 branch. `describe` routes a 4 onto the
     *  PM description for the same reason `ArcCodec.h` does - a caller still
     *  holding a 4 keeps the card it had before the bank existed. */
    enum class Material
    {
        Osc = 0,      // the wavetable arcs
        Sample = 1,   // the sample slot, transposed
        Live = 2,     // the microphone, transposed
        Pm = 3,       // the phase modulation arcs
        Bank = 5      // the additive bank, partials riding the arc
    };

    /** A control of the material inspector. */
    enum class Control
    {
        // the shared ones
        Wave,            // the carrier wave - it lives in the voice card
        Ref,             // the material's reference pitch
        // the Osc tab - the polyagogy (the wave page's own)
        ModUse, ModRate, ModDepth,
        // the Sample tab
        Slot, LoadSample, Reverse, Level, SamplePitch, Grain,
        Normalise, Fade, Reset, InputGain, Monitor, Capture,
        WaveFromSlot, Extract,
        // the Live tab
        LivePitch, LiveGrain, LiveReverseLength, LiveReverse,
        // the PM tab
        PmOps, PmPreset, PmRatio, PmIndex, PmIndexEnv, PmFeedback,
        PmImport, PmExport,
        // the Bank tab - the additive bank (U9g). Its domains are the voice's
        // own (Source/AdditiveVoice.h); the roles here only name them.
        BankCount, BankBase, BankRolloff, BankOdd, BankNormalise,
        count
    };

    /** How a cell of the material card is drawn. R5.7: the vocabulary the
        panel descriptions share (Source/InspectorCell.h). */
    using Kind = upic::inspector::Kind;

    /** One cell of the material card. */
    struct Cell
    {
        Control control = Control::Wave;
        Kind kind = Kind::Plain;
        int labelWidth = 0;   // the caption's width (design units)
        int width = 0;        // the control's width (design units)
        bool newLine = false; // the cell starts a new line in its card
        bool spansRows = false; // the cell takes the card's right column and
                                 // spans the rows beside it (a knob)
    };

    /** What the inspector says about one material. */
    struct Description
    {
        Material material = Material::Osc;
        const char* name = "";      // the tab's label
        const char* tooltip = "";   // the tab's tooltip
        const char* hint = "";      // the sidebar's explanation
        std::vector<Cell> card;         // the material card's cells, in order
        std::vector<Control> shown;     // the controls the material shows

        /** Does the material show this control? */
        bool shows (Control control) const
        {
            for (auto c : shown)
                if (c == control) return true;
            return false;
        }
    };

    /** The material's description. The mode is the canvas's layer. */
    inline const Description& describe (int mode)
    {
        static const Description descriptions[] =
        {
            // --- the Osc tab: the polyagogy (the wave page's own) -----------
            {
                Material::Osc, "Osc",
                "Osc tab: oscillator arcs (wavetables)",
                "Osc: draw arcs on the wavetable\n"
                "Wave = carrier, Env = amplitude",
                {
                    { Control::ModUse,   Kind::Labelled, 56, 150 },
                    { Control::ModRate,  Kind::Knob,     34,   0 },
                    { Control::ModDepth, Kind::Knob,     40,   0 }
                },
                { Control::Wave, Control::ModUse, Control::ModRate, Control::ModDepth }
            },
            // --- the Sample tab: the slot and its own edits -------------------
            {
                Material::Sample, "Sample",
                "Sample tab: sample arcs - Slot, Load sample, In/Mon/Capture above",
                "Sample: Pitch sets how arcs transpose the slot\n"
                "Reference = unison",
                {
                    // v1.35: the card is two rows, like the Pitch card's
                    // button row and its own row below it. The first row is
                    // the slot, the two buttons and the pitch mode; the
                    // second row is the slot's own edits.
                    //
                    // v1.36: the four knobs are the card's right column and
                    // span both rows (the Pitch card's layout) - otherwise
                    // they would share the edits row, and their height would
                    // leave an empty band between the two rows.
                    { Control::Slot,         Kind::Labelled, 34, 180 },
                    { Control::LoadSample,   Kind::Plain,     0, 110 },
                    { Control::Reverse,      Kind::Plain,     0,  64 },
                    { Control::Ref,          Kind::Knob,     34,   0, false, true },
                    { Control::Level,        Kind::Knob,     34,   0, false, true },
                    { Control::SamplePitch,  Kind::Labelled, 34, 180 },
                    { Control::Grain,        Kind::Knob,     40,   0, false, true },
                    // the second row starts here
                    { Control::Normalise,    Kind::Plain,     0,  64, true },
                    { Control::Fade,         Kind::Plain,     0,  64 },
                    { Control::Reset,        Kind::Plain,     0,  64 },
                    { Control::InputGain,    Kind::Knob,     30,   0, false, true },
                    { Control::Monitor,      Kind::Plain,     0,  64 },
                    { Control::Capture,      Kind::Plain,     0,  84 },
                    { Control::WaveFromSlot, Kind::Plain,     0, 110 },
                    { Control::Extract,      Kind::Plain,     0,  82 }
                },
                {
                    Control::Ref, Control::Slot, Control::LoadSample, Control::Reverse,
                    Control::Level, Control::SamplePitch, Control::Grain,
                    Control::Normalise, Control::Fade, Control::Reset,
                    Control::InputGain, Control::Monitor, Control::Capture,
                    Control::WaveFromSlot, Control::Extract
                }
            },
            // --- the Live tab: the microphone ---------------------------------
            {
                Material::Live, "Live",
                "Live tab: arcs transpose the mic input in realtime",
                "Live: arcs multiply the input pitch\n"
                "1x = input, 2x = octave up",
                {
                    { Control::Ref,               Kind::Knob,     34,   0 },
                    { Control::LivePitch,         Kind::Labelled, 42, 180 },
                    { Control::LiveGrain,         Kind::Knob,     40,   0 },
                    { Control::LiveReverseLength, Kind::Labelled, 52,  90 },
                    { Control::LiveReverse,       Kind::Plain,     0,  64 }
                },
                {
                    Control::Ref, Control::LivePitch, Control::LiveGrain,
                    Control::LiveReverseLength, Control::LiveReverse
                }
            },
            // --- the PM tab: the phase modulation ----------------------------
            {
                Material::Pm, "PM",
                "PM tab: 2-op phase-modulation arcs",
                "PM: Ratio x Index into the carrier phase\n"
                "Index env shapes the modulation index",
                {
                    { Control::PmOps,       Kind::Labelled, 34,  80 },
                    { Control::PmPreset,    Kind::Labelled, 44, 180 },
                    { Control::PmRatio,     Kind::Knob,     40,   0 },
                    { Control::PmIndex,     Kind::Knob,     40,   0 },
                    { Control::PmIndexEnv,  Kind::Labelled, 46, 120 },
                    { Control::PmFeedback,  Kind::Knob,     42,   0 },
                    { Control::PmImport,    Kind::Plain,     0,  64 },
                    { Control::PmExport,    Kind::Plain,     0,  64 }
                },
                {
                    Control::Wave, Control::PmOps, Control::PmPreset, Control::PmRatio,
                    Control::PmIndex, Control::PmIndexEnv, Control::PmFeedback,
                    Control::PmImport, Control::PmExport
                }
            },
            // --- the Bank tab: the additive bank (U9g) -----------------------
            //
            // No Ref and no carrier wave, and that is the material rather than an
            // omission: every partial is a multiple of the frequency the arc is
            // drawn at, so there is no slot or microphone to anchor and no stored
            // cycle to shape - the sum of sines is the timbre (U9e's reason).
            {
                Material::Bank, "Bank",
                "Bank tab: additive partials riding the arc",
                "Bank: every partial rides the arc's pitch\n"
                "Count = voices, Rolloff tilts them down",
                {
                    { Control::BankOdd,      Kind::Plain,     0,  74 },
                    { Control::BankNormalise, Kind::Plain,    0,  94 },
                    { Control::BankCount,    Kind::Knob,     42,   0 },
                    { Control::BankBase,     Kind::Knob,     34,   0 },
                    { Control::BankRolloff,  Kind::Knob,     46,   0 }
                },
                {
                    Control::BankCount, Control::BankBase, Control::BankRolloff,
                    Control::BankOdd, Control::BankNormalise
                }
            }
        };

        // The description is found by the mode, not by its position: the modes
        // run 0, 1, 2, 3, 5 and the table runs 0..4. A positional index made any
        // fifth material read as the first one, which is how a bank arc came to
        // show the oscillator's card.
        int slot = 0;
        switch (mode)
        {
            case 1:  slot = 1; break;
            case 2:  slot = 2; break;
            case 3:
            case 4:  slot = 3; break;   // 4 is the gap; it keeps PM's card
            case 5:  slot = 4; break;
            default: slot = 0; break;   // negative and unknown modes stay Osc
        }
        return descriptions[slot];
    }

    /** The material's description, by the material itself. */
    inline const Description& describe (Material material)
    {
        return describe ((int) material);
    }

    /** The mode a canvas can hold, from any mode it was handed.
     *
     *  The rule the piece format already applies (`ArcCodec.h`): the mode is
     *  clamped into the materials that exist, and 4 - which is GENDYN on the
     *  host material and no arc at all - closes onto the material beside it.
     *  Three sites need this (`setMaterial`, the selection's read-back, and the
     *  canvas's layer) and a canvas whose layer disagrees with its tab shows one
     *  material's card while drawing another's arcs, so they share the door. */
    inline int canvasModeFor (int mode)
    {
        if (mode < 0) return 0;
        if (mode == 4) return 3;
        return mode > (int) Material::Bank ? (int) Material::Bank : mode;
    }

    /** Every material an arc can wear, in the order the tab strip reads.
     *
     *  This is the set, not a count of it: a surface that offers materials (the
     *  strip, the generator's target, the arc list's groups) should walk it
     *  instead of writing the literals out, which is how a fifth material ends up
     *  reachable from one surface and missing from another. 4 is absent on
     *  purpose - that number is GENDYN on a host voice and never an arc, so a
     *  table containing it would name a material the canvas cannot hold. */
    inline const std::vector<int>& canvasModes()
    {
        static const std::vector<int> modes = { (int) Material::Osc,
                                                (int) Material::Sample,
                                                (int) Material::Live,
                                                (int) Material::Pm,
                                                (int) Material::Bank };
        return modes;
    }

    /** The mode a host voice material can hold, from the layer it was handed.
     *
     *  The host's material is a different domain from an arc's: its 4 is GENDYN
     *  (`GuerreroImport.h`) and `PieceCodec.h` refuses a stored row outside 0..3
     *  outright, so a row written past 3 is not clamped on read - it is dropped,
     *  and the voice loses its material at the next open. The bank therefore has
     *  no host reading: it comes back as the oscillator's, which is what a bank
     *  is built from (the arc's pitch and envelope, partials instead of one
     *  cycle) and keeps the projected events sounding instead of vanishing. */
    inline int hostMaterialModeFor (int mode)
    {
        const int canvas = canvasModeFor (mode);
        return canvas == (int) Material::Bank ? (int) Material::Osc : canvas;
    }

    /** Every control the inspector knows - the ones the visibility pass walks. */
    inline const std::vector<Control>& allControls()
    {
        static const std::vector<Control> controls =
        {
            Control::Wave, Control::Ref,
            Control::ModUse, Control::ModRate, Control::ModDepth,
            Control::Slot, Control::LoadSample, Control::Reverse, Control::Level,
            Control::SamplePitch, Control::Grain, Control::Normalise, Control::Fade,
            Control::Reset, Control::InputGain, Control::Monitor, Control::Capture,
            Control::WaveFromSlot, Control::Extract,
            Control::LivePitch, Control::LiveGrain, Control::LiveReverseLength,
            Control::LiveReverse,
            Control::PmOps, Control::PmPreset, Control::PmRatio, Control::PmIndex,
            Control::PmIndexEnv, Control::PmFeedback, Control::PmImport, Control::PmExport,
            Control::BankCount, Control::BankBase, Control::BankRolloff,
            Control::BankOdd, Control::BankNormalise
        };
        return controls;
    }
}
