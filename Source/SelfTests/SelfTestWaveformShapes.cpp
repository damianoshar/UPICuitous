#include "../ExactValue.h"
#include <JuceHeader.h>

#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../MainComponent.h"
#include "../WaveformShapes.h"
#include "../WaveformCodec.h"

#include <algorithm>
#include <cmath>
#include <vector>

//==============================================================================
// D16: the waveform editor's shape tools and additive partials.
//
// The generators and the commands are pure functions over the wave's sample
// buffer, so the formulas, the deterministic noise, the partial sum and the
// whole-wave arithmetic are pinned without a window. The editor rig then
// pins the contract every command shares with the preset row: one wave
// transaction, one undo step, and the same model and file format.
//==============================================================================

namespace
{
    bool near (float a, float b, float epsilon = 1.0e-5f)
    {
        return std::abs (a - b) <= epsilon;
    }

    float maxAbs (const std::vector<float>& values)
    {
        float m = 0.0f;
        for (auto v : values) m = std::max (m, std::abs (v));
        return m;
    }

    bool allFinite (const std::vector<float>& values)
    {
        for (auto v : values) if (! std::isfinite (v)) return false;
        return true;
    }

    juce::Component* findNamed (juce::Component& c, const juce::String& name)
    {
        if (c.getName() == name) return &c;
        for (int i = 0; i < c.getNumChildComponents(); ++i)
            if (auto* r = findNamed (*c.getChildComponent (i), name)) return r;
        return nullptr;
    }

    bool asciiOnly (const juce::String& text)
    {
        for (auto c : text)
            if ((int) c < 0 || (int) c > 127) return false;
        return true;
    }

    bool sameSamples (const std::vector<float>& a, const std::vector<float>& b)
    {
        return a.size() == b.size()
               && std::equal (a.begin(), a.end(), b.begin(),
                              [] (float x, float y) { return upic::exactlyEqual (x, y); });
    }
}

void upic::runWaveformShapeChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    namespace ws = upic::wave_shapes;

    // --- the generators match their formulas ------------------------------
    {
        const int n = 8;
        const auto sine = ws::shapeSamples (ws::Shape::Sine, n);
        const auto saw = ws::shapeSamples (ws::Shape::Saw, n);
        const auto square = ws::shapeSamples (ws::Shape::Square, n);
        const auto triangle = ws::shapeSamples (ws::Shape::Triangle, n);

        bool sineOk = (int) sine.size() == n;
        bool sawOk = (int) saw.size() == n;
        bool squareOk = (int) square.size() == n;
        bool triangleOk = (int) triangle.size() == n;
        for (int i = 0; i < n; ++i)
        {
            sineOk = sineOk
                && near (sine[(size_t) i],
                         (float) std::sin (ws::kTwoPi * (double) i / (double) n), 1.0e-6f);
            sawOk = sawOk && near (saw[(size_t) i],
                                   2.0f * (float) i / (float) n - 1.0f, 1.0e-6f);
            squareOk = squareOk
                && upic::exactlyEqual (square[(size_t) i], (i < n / 2 ? 1.0f : -1.0f));

            const float p = (float) i / (float) n;
            const float expected = p < 0.25f ? p * 4.0f
                                 : (p < 0.75f ? 2.0f - p * 4.0f
                                              : p * 4.0f - 4.0f);
            triangleOk = triangleOk && near (triangle[(size_t) i], expected, 1.0e-6f);
        }

        check (sineOk, "D16 the Sine shape is the sine formula");
        check (sawOk, "D16 the Saw shape is the ramp formula");
        check (squareOk, "D16 the Square shape is the square formula");
        check (triangleOk, "D16 the Triangle shape is the triangle formula");

        // The full-size tables are the presets' own tables.
        upic::Waveform w;
        w.makeSine();
        check (sameSamples (w.samples, ws::shapeSamples (ws::Shape::Sine, upic::kWaveSize)),
               "D16 the generator's full table is the Sine preset's table");
        w.makeSaw();
        check (sameSamples (w.samples, ws::shapeSamples (ws::Shape::Saw, upic::kWaveSize)),
               "D16 the generator's full table is the Saw preset's table");
        w.makeSquare();
        check (sameSamples (w.samples, ws::shapeSamples (ws::Shape::Square, upic::kWaveSize)),
               "D16 the generator's full table is the Square preset's table");
        w.makeTriangle();
        check (sameSamples (w.samples, ws::shapeSamples (ws::Shape::Triangle, upic::kWaveSize)),
               "D16 the generator's full table is the Triangle preset's table");
    }

    // --- the noise is seeded and reproducible ------------------------------
    {
        const auto a = ws::shapeSamples (ws::Shape::Noise, 128, 1234u);
        const auto b = ws::shapeSamples (ws::Shape::Noise, 128, 1234u);
        const auto c = ws::shapeSamples (ws::Shape::Noise, 128, 1235u);

        bool inRange = (int) a.size() == 128;
        for (auto v : a) inRange = inRange && v >= -1.0f && v < 1.0f;

        check (sameSamples (a, b), "D16 the same noise seed makes the same table");
        check (! sameSamples (a, c), "D16 a different noise seed makes a different table");
        check (inRange && allFinite (a), "D16 the noise stays in the cycle's range");
    }

    // --- the additive partials --------------------------------------------
    {
        const std::vector<ws::Partial> partials {
            { 1.0f, 0.0f }, { 0.5f, 0.25f }
        };
        const int n = 16;
        const auto raw = ws::additiveCycle (partials, n);

        bool formula = (int) raw.size() == n;
        for (int i = 0; i < n; ++i)
        {
            const double expected =
                std::sin (ws::kTwoPi * (1.0 * (double) i / (double) n + 0.0))
                + 0.5 * std::sin (ws::kTwoPi * (2.0 * (double) i / (double) n + 0.25));
            formula = formula && near (raw[(size_t) i], (float) expected, 1.0e-5f);
        }
        check (formula, "D16 the additive sum is the partials' formula");

        const auto normalized = ws::additiveCycleNormalized (partials, n);
        check (near (maxAbs (normalized), ws::kNormalPeak, 1.0e-5f),
               "D16 the normalized partial sum peaks just under full scale",
               juce::String (maxAbs (normalized), 6));

        const auto silent = ws::additiveCycleNormalized (
            { { 0.0f, 0.0f }, { 0.0f, 0.0f } }, n);
        check (upic::exactlyEqual (maxAbs (silent), 0.0f) && allFinite (silent),
               "D16 a silent partial sum stays silent");

        const auto empty = ws::additiveCycleNormalized ({}, n);
        check (upic::exactlyEqual (maxAbs (empty), 0.0f) && allFinite (empty),
               "D16 an empty partial list makes a silent cycle");

        const auto built = ws::partialsFromLists (3, { 1.0f, 0.5f }, { 0.25f });
        check (built.size() == 3
               && near (built[0].amplitude, 1.0f) && near (built[0].phase, 0.25f)
               && near (built[1].amplitude, 0.5f) && near (built[1].phase, 0.0f)
               && near (built[2].amplitude, 0.0f) && near (built[2].phase, 0.0f),
               "D16 the fields become the partial list");

        const auto parsed = ws::parseValues ("1, 0.5, -0.25");
        check (parsed.size() == 3 && near (parsed[0], 1.0f)
               && near (parsed[1], 0.5f) && near (parsed[2], -0.25f),
               "D16 the editor's comma-separated fields parse in order");
        check (ws::parseValues ("").empty(),
               "D16 an empty field is an empty partial list");
    }

    // --- the whole-wave arithmetic ----------------------------------------
    {
        std::vector<float> s { 0.5f, -0.5f, 0.25f, -0.25f };
        auto cycle = s;
        check (ws::normalize (cycle) && near (maxAbs (cycle), 1.0f),
               "D16 Normalize scales the peak to full scale");
        check (near (cycle[0], 1.0f) && near (cycle[1], -1.0f)
               && near (cycle[2], 0.5f) && near (cycle[3], -0.5f),
               "D16 Normalize keeps the cycle's shape");

        cycle = s;
        ws::invert (cycle);
        check (near (cycle[0], -0.5f) && near (cycle[1], 0.5f)
               && near (cycle[2], -0.25f) && near (cycle[3], 0.25f),
               "D16 Invert flips every sample");

        cycle = { 1.0f, 2.0f, 3.0f, 4.0f };
        ws::reverse (cycle);
        check (upic::exactlyEqual (cycle[0], 4.0f) && upic::exactlyEqual (cycle[1], 3.0f) && upic::exactlyEqual (cycle[2], 2.0f) && upic::exactlyEqual (cycle[3], 1.0f),
               "D16 Reverse mirrors the cycle");

        cycle = { 1.0f, 2.0f, 3.0f, 4.0f };
        ws::removeDc (cycle);
        bool meanZero = near (cycle[0], -1.5f) && near (cycle[1], -0.5f)
                        && near (cycle[2], 0.5f) && near (cycle[3], 1.5f);
        double sum = 0.0;
        for (auto v : cycle) sum += (double) v;
        meanZero = meanZero && std::abs (sum) < 1.0e-5;
        check (meanZero, "D16 Remove DC subtracts the cycle's mean");

        cycle = { 0.0f, 1.0f, 4.0f };
        ws::smooth (cycle, 1);
        check (near (cycle[0], 1.25f) && near (cycle[1], 1.5f) && near (cycle[2], 2.25f),
               "D16 Smooth is the wrap-around weighted mean");

        // Silence and empty buffers are never a division by zero.
        std::vector<float> silence (16, 0.0f);
        const auto before = silence;
        check (! ws::normalize (silence) && sameSamples (silence, before),
               "D16 Normalize leaves silence alone");
        ws::removeDc (silence);
        ws::smooth (silence, 3);
        check (sameSamples (silence, before) && allFinite (silence),
               "D16 silence survives Remove DC and Smooth");
        std::vector<float> emptyBuffer;
        ws::applyWholeWave (emptyBuffer, ws::WholeWave::Normalize);
        ws::applyWholeWave (emptyBuffer, ws::WholeWave::Invert);
        ws::applyWholeWave (emptyBuffer, ws::WholeWave::Reverse);
        ws::applyWholeWave (emptyBuffer, ws::WholeWave::RemoveDc);
        ws::applyWholeWave (emptyBuffer, ws::WholeWave::Smooth);
        check (emptyBuffer.empty(), "D16 the whole-wave commands accept an empty buffer");

        cycle = { 1.0f, 2.0f, 3.0f };
        ws::applyWholeWave (cycle, ws::WholeWave::Smooth);
        check (near (cycle[0], 1.984375f) && near (cycle[1], 2.0f) && near (cycle[2], 2.015625f),
               "D16 the Smooth command is the editor's three passes");
    }

    // --- the editor: one transaction, one undo step ----------------------
    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);
    {
        check (mc.loadFromVar (juce::JSON::parse (
                   "{\"pages\":[{\"duration\":4.0,\"arcs\":[]}]}")),
               "D16 the editor rig's empty page loads");

        auto& waves = SelfTestAccess::waveforms (mc);
        check (! waves.empty(), "D16 the editor rig has a wavetable");
        const int waveId = waves.empty() ? 0 : waves.front().id;
        SelfTestAccess::selectWaveform (mc, waveId);

        auto waveNow = [&]() -> const upic::Waveform*
        {
            for (const auto& w : waves) if (w.id == waveId) return &w;
            return nullptr;
        };

        auto* shapeSine = dynamic_cast<juce::Button*> (
            findNamed (mc, "waveShapeSineBtn"));
        auto* shapeSaw = dynamic_cast<juce::Button*> (
            findNamed (mc, "waveShapeSawBtn"));
        auto* wholeInvert = dynamic_cast<juce::Button*> (
            findNamed (mc, "waveWholeInvertBtn"));
        auto* buildBtn = dynamic_cast<juce::Button*> (
            findNamed (mc, "wavePartialsBuildBtn"));
        auto* ampsEdit = dynamic_cast<juce::TextEditor*> (
            findNamed (mc, "wavePartialsAmpsEdit"));
        auto* phasesEdit = dynamic_cast<juce::TextEditor*> (
            findNamed (mc, "wavePartialsPhasesEdit"));
        auto* countSlider = dynamic_cast<juce::Slider*> (
            findNamed (mc, "wavePartialsCountSlider"));
        check (shapeSine != nullptr && wholeInvert != nullptr && buildBtn != nullptr
               && shapeSaw != nullptr
               && ampsEdit != nullptr && phasesEdit != nullptr && countSlider != nullptr,
               "D16 the tools card owns its commands and partial fields");

        if (shapeSine != nullptr && wholeInvert != nullptr && buildBtn != nullptr
            && shapeSaw != nullptr
            && ampsEdit != nullptr && phasesEdit != nullptr && countSlider != nullptr
            && waveNow() != nullptr)
        {
            // Start from a table the Sine shape is not: the bank's default
            // wave is already a sine, so the Saw shape makes the difference
            // visible. It is a transaction of its own; the shape checks
            // below count from after it.
            shapeSaw->onClick();
            const auto original = waveNow()->samples;
            const int depth0 = mc.undoDepth();

            // a shape: one transaction, one step
            shapeSine->onClick();
            const auto sineTable = waveNow()->samples;
            check (mc.undoDepth() == depth0 + 1,
                   "D16 a shape is one undo step",
                   juce::String (mc.undoDepth() - depth0));
            check (sineTable.size() == (size_t) upic::kWaveSize
                   && ! sameSamples (sineTable, original),
                   "D16 a shape rebuilds the wave at the default size");
            mc.undo();
            check (mc.undoDepth() == depth0 && sameSamples (waveNow()->samples, original),
                   "D16 undo restores the exact table before a shape");

            // a whole-wave command: one transaction, one step
            wholeInvert->onClick();
            const auto inverted = waveNow()->samples;
            bool negated = inverted.size() == original.size();
            for (size_t i = 0; i < inverted.size() && negated; ++i)
                negated = near (inverted[i], -original[i]);
            check (mc.undoDepth() == depth0 + 1 && negated,
                   "D16 Invert is one undo step, and it negates the table");
            mc.undo();
            check (mc.undoDepth() == depth0 && sameSamples (waveNow()->samples, original),
                   "D16 undo restores the exact table before Invert");

            // the additive cycle: one transaction, one step
            countSlider->setValue (2.0, juce::dontSendNotification);
            ampsEdit->setText ("1, 0.5", false);
            phasesEdit->setText ("0, 0.25", false);
            buildBtn->onClick();
            const auto expected = ws::additiveCycleNormalized (
                ws::partialsFromLists (2, { 1.0f, 0.5f }, { 0.0f, 0.25f }),
                upic::kWaveSize);
            check (mc.undoDepth() == depth0 + 1
                   && sameSamples (waveNow()->samples, expected),
                   "D16 Build is one undo step and rebuilds the partial sum");
            mc.undo();
            check (mc.undoDepth() == depth0 && sameSamples (waveNow()->samples, original),
                   "D16 undo restores the exact table before Build");

            // The wave is still the wave the file format carries: the same
            // sample count and the same codec round trip.
            const auto var = upic::waveformToVar (*waveNow());
            const auto back = upic::waveformFromVar (var, waveId);
            check (back.samples.size() == waveNow()->samples.size()
                   && sameSamples (back.samples, waveNow()->samples),
                   "D16 the tools leave the wave's format and codec unchanged");
        }
    }

    // --- the card, its opener and the controls ---------------------------
    {
        auto* opener = dynamic_cast<juce::Button*> (findNamed (mc, "waveToolsBtn"));
        check (opener != nullptr && opener->isVisible(),
               "D16 the waveform editor has a visible compact opener");

        auto* popup = dynamic_cast<WaveformToolsPopup*> (findNamed (mc, "waveToolsPopup"));
        check (popup != nullptr && ! popup->isVisible(),
               "D16 the tools card starts closed");

        if (opener != nullptr && popup != nullptr)
        {
            opener->onClick();
            check (popup->isVisible()
                   && popup->getBounds() == mc.getLocalBounds(),
                   "D16 the opener shows the tools card over the window");

            const auto card = popup->cardRect();
            check (! card.isEmpty()
                   && popup->getLocalBounds().contains (card),
                   "D16 the tools card keeps the overlay card geometry");

            struct Expected
            {
                const char* name;
                const char* caption;
            };
            const Expected expected[] = {
                { "waveShapeSineBtn", "Sine" },
                { "waveShapeSawBtn", "Saw" },
                { "waveShapeSqrBtn", "Sqr" },
                { "waveShapeTriBtn", "Tri" },
                { "waveShapeNoiseBtn", "Noise" },
                { "waveWholeNormalizeBtn", "Normalize" },
                { "waveWholeInvertBtn", "Invert" },
                { "waveWholeReverseBtn", "Reverse" },
                { "waveWholeDcBtn", "Remove DC" },
                { "waveWholeSmoothBtn", "Smooth x3" },
                { "wavePartialsBuildBtn", "Build cycle from partials" },
                { "waveToolsDoneBtn", "Done" }
            };

            int missing = 0, wrong = 0, outside = 0, nonAscii = 0;
            juce::String missingList, wrongList, outsideList, nonAsciiList;
            for (const auto& e : expected)
            {
                auto* b = dynamic_cast<juce::TextButton*> (findNamed (*popup, e.name));
                if (b == nullptr)
                {
                    ++missing;
                    if (missingList.isEmpty()) missingList = e.name;
                    continue;
                }
                if (b->getButtonText() != e.caption)
                {
                    ++wrong;
                    if (wrongList.isEmpty())
                        wrongList = juce::String (e.name) + " -> " + b->getButtonText();
                }
                if (! b->isVisible() || ! card.contains (b->getBounds()))
                {
                    ++outside;
                    if (outsideList.isEmpty()) outsideList = e.name;
                }
                if (! asciiOnly (b->getButtonText()) || ! asciiOnly (b->getTooltip()))
                {
                    ++nonAscii;
                    if (nonAsciiList.isEmpty()) nonAsciiList = e.name;
                }
            }
            check (missing == 0, "D16 the tools card has every command",
                   missingList);
            check (wrong == 0, "D16 the tools card's captions are its own",
                   wrongList);
            check (outside == 0,
                   "D16 every tools control sits inside the card",
                   outsideList);
            check (nonAscii == 0,
                   "D16 the tools card's words are ASCII",
                   nonAsciiList);

            auto* seed = dynamic_cast<juce::Slider*> (findNamed (*popup, "waveSeedSlider"));
            auto* count = dynamic_cast<juce::Slider*> (
                findNamed (*popup, "wavePartialsCountSlider"));
            check (seed != nullptr && count != nullptr
                   && card.contains (seed->getBounds())
                   && card.contains (count->getBounds()),
                   "D16 the seed and partial count sit inside the card");

            // Escape closes the card and puts it back where it was.
            const bool consumed = mc.keyPressed (
                juce::KeyPress (juce::KeyPress::escapeKey));
            check (consumed && ! popup->isVisible(),
                   "D16 Escape closes the tools card");
            popup->setVisible (false);
        }
    }
}
