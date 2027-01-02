#include "../ExactValue.h"
#include <JuceHeader.h>

#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../MainComponent.h"
#include "../EnvelopeShapes.h"
#include "../EnvelopeToolsPopup.h"
#include "../EnvelopeCodec.h"

#include <algorithm>
#include <cmath>
#include <vector>

//==============================================================================
// D17: the envelope editor's shape tools.
//
// The generators and the whole-curve commands are pure functions over the
// envelope's point vector, so the formulas, the decay fit, the mirrors, the
// scaling and the clamps are pinned without a window. The editor rig then
// pins the contract every command shares with the presets: one envelope
// transaction, one undo step, and the same model and file format.
//==============================================================================

namespace
{
    bool near (float a, float b, float epsilon = 1.0e-5f)
    {
        return std::abs (a - b) <= epsilon;
    }

    bool inside (const std::vector<upic::EnvPoint>& pts)
    {
        for (const auto& p : pts)
            if (p.x < -1.0e-6f || p.x > 1.0f + 1.0e-6f
                || p.y < -1.0e-6f || p.y > 1.0f + 1.0e-6f)
                return false;
        return true;
    }

    bool samePoints (const std::vector<upic::EnvPoint>& a,
                     const std::vector<upic::EnvPoint>& b)
    {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (! upic::exactlyEqual (a[i].x, b[i].x) || ! upic::exactlyEqual (a[i].y, b[i].y)) return false;
        return true;
    }

    bool samePointsNear (const std::vector<upic::EnvPoint>& a,
                         const std::vector<upic::EnvPoint>& b,
                         float epsilon = 1.0e-5f)
    {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (! near (a[i].x, b[i].x, epsilon)
                || ! near (a[i].y, b[i].y, epsilon)) return false;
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
}

void upic::runEnvelopeShapeChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    namespace es = upic::env_shapes;

    // --- the decay curve and the generators -------------------------------
    {
        check (near (es::curveAt (0.0f, 1.0f, 0.0f, 4.0f), 1.0f)
               && near (es::curveAt (1.0f, 1.0f, 0.0f, 4.0f), 0.0f),
               "D17 the decay curve lands on both of its ends");
        check (near (es::curveAt (0.25f, 1.0f, 0.0f, 0.0f), 0.75f)
               && near (es::curveAt (0.5f, 0.0f, 1.0f, 0.0f), 0.5f),
               "D17 a zero rate is the straight line");
        check (es::curveAt (0.3f, 1.0f, 0.0f, 4.0f)
               < es::curveAt (0.3f, 1.0f, 0.0f, 0.0f)
               && es::curveAt (0.3f, 1.0f, 0.0f, 4.0f) > 0.0f,
               "D17 a positive rate falls away from the first end");

        const int n = 5;
        const auto decay = es::generate<upic::EnvPoint> (es::Generator::Decay, n, 4.0f);
        const auto ramp  = es::generate<upic::EnvPoint> (es::Generator::Ramp, n);
        const auto swell = es::generate<upic::EnvPoint> (es::Generator::Swell, n, 4.0f);

        bool decayOk = (int) decay.size() == n;
        bool rampOk = (int) ramp.size() == n;
        bool swellOk = (int) swell.size() == n;
        bool decayFalls = true, rampLine = true, swellRises = true;
        for (int i = 0; i < n; ++i)
        {
            const float u = (float) i / (float) (n - 1);
            decayOk = decayOk && near (decay[(size_t) i].x, u)
                && near (decay[(size_t) i].y, es::curveAt (u, 1.0f, 0.0f, 4.0f));
            rampOk = rampOk && near (ramp[(size_t) i].x, u)
                && near (ramp[(size_t) i].y, 1.0f - u);
            swellOk = swellOk && near (swell[(size_t) i].x, u)
                && near (swell[(size_t) i].y, es::curveAt (u, 0.0f, 1.0f, 4.0f));

            if (i > 0)
            {
                decayFalls = decayFalls && decay[(size_t) i].y < decay[(size_t) i - 1].y;
                swellRises = swellRises && swell[(size_t) i].y > swell[(size_t) i - 1].y;
                rampLine = rampLine
                    && near (ramp[(size_t) i].y - ramp[(size_t) i - 1].y,
                             -1.0f / (float) (n - 1));
            }
        }

        check (decayOk && decayFalls, "D17 the Decay generator is the exponential from full gain to silence");
        check (rampOk && rampLine, "D17 the Ramp generator is the straight line from full gain to silence");
        check (swellOk && swellRises, "D17 the Swell generator is the exponential from silence to full gain");

        check (near (decay.front().y, 1.0f) && near (decay.back().y, 0.0f)
               && near (swell.front().y, 0.0f) && near (swell.back().y, 1.0f),
               "D17 the generators start and end on the full and silent ends");

        const auto two = es::generate<upic::EnvPoint> (es::Generator::Decay, 1, 4.0f);
        const auto many = es::generate<upic::EnvPoint> (es::Generator::Decay, 500, 4.0f);
        check (two.size() == 2 && many.size() == (size_t) es::kMaxGeneratedPoints,
               "D17 the generator's count clamps to two and the maximum");
        check (inside (decay) && inside (ramp) && inside (swell) && inside (many),
               "D17 the generated curves sit inside the unit square");
    }

    // --- the exponential fit ----------------------------------------------
    {
        std::vector<upic::EnvPoint> curve { { 0.0f, 1.0f }, { 0.5f, 0.1f }, { 1.0f, 0.0f } };
        const float interior = curve[1].y;
        const bool fit = es::fitDecay (curve, 4.0f);

        check (fit && near (curve[1].y, es::curveAt (0.5f, 1.0f, 0.0f, 4.0f)),
               "D17 Fit decay rewrites the interior onto the decay curve",
               juce::String (curve[1].y, 6));
        check (curve.size() == 3 && near (curve.front().x, 0.0f)
               && near (curve.front().y, 1.0f)
               && near (curve.back().x, 1.0f) && near (curve.back().y, 0.0f),
               "D17 Fit decay keeps points");
        check (! near (curve[1].y, interior, 1.0e-3f),
               "D17 Fit decay actually reshapes a curve off the decay");

        std::vector<upic::EnvPoint> linear { { 0.0f, 1.0f }, { 0.5f, 0.9f }, { 1.0f, 0.0f } };
        es::fitDecay (linear, 0.0f);
        check (near (linear[1].y, 0.5f), "D17 Fit decay at rate zero is the straight line");

        // The ends survive oddly ordered input too.
        std::vector<upic::EnvPoint> unordered { { 1.0f, 0.25f }, { 0.0f, 0.75f }, { 0.5f, 99.0f } };
        const bool sortedFit = es::fitDecay (unordered, 4.0f);
        check (sortedFit && near (unordered.front().x, 0.0f)
               && near (unordered.front().y, 0.75f)
               && near (unordered.back().x, 1.0f)
               && near (unordered.back().y, 0.25f),
               "D17 Fit decay sorts by time and pins the curve's own ends");

        std::vector<upic::EnvPoint> single { { 0.5f, 0.5f } };
        const auto singleBefore = single;
        check (! es::fitDecay (single, 4.0f) && samePoints (single, singleBefore),
               "D17 Fit decay refuses a single-point curve");
        std::vector<upic::EnvPoint> empty;
        check (! es::fitDecay (empty, 4.0f), "D17 Fit decay refuses an empty curve");

        std::vector<upic::EnvPoint> flat { { 0.5f, 1.0f }, { 0.5f, 0.0f } };
        const auto flatBefore = flat;
        check (! es::fitDecay (flat, 4.0f) && samePoints (flat, flatBefore),
               "D17 Fit decay refuses a curve with no time span");
    }

    // --- the mirrors -------------------------------------------------------
    {
        std::vector<upic::EnvPoint> curve { { 0.0f, 0.1f }, { 0.5f, 0.9f }, { 1.0f, 0.3f } };
        check (es::mirrorTime (curve) && near (curve[0].x, 0.0f) && near (curve[0].y, 0.3f)
               && near (curve[1].x, 0.5f) && near (curve[1].y, 0.9f)
               && near (curve[2].x, 1.0f) && near (curve[2].y, 0.1f),
               "D17 Mirror time reflects the curve about its middle");

        std::vector<upic::EnvPoint> uneven { { 0.0f, 0.1f }, { 0.25f, 0.4f }, { 1.0f, 0.3f } };
        es::mirrorTime (uneven);
        check (near (uneven[0].x, 0.0f) && near (uneven[0].y, 0.3f)
               && near (uneven[1].x, 0.75f) && near (uneven[1].y, 0.4f)
               && near (uneven[2].x, 1.0f) && near (uneven[2].y, 0.1f),
               "D17 Mirror time keeps the point times sorted");

        std::vector<upic::EnvPoint> amp { { 0.0f, 0.1f }, { 0.5f, 0.9f }, { 1.0f, 0.3f } };
        check (es::mirrorAmp (amp) && near (amp[0].y, 0.9f) && near (amp[1].y, 0.1f)
               && near (amp[2].y, 0.7f)
               && near (amp[0].x, 0.0f) && near (amp[1].x, 0.5f),
               "D17 Mirror amp reflects the curve about half gain");

        std::vector<upic::EnvPoint> empty;
        check (! es::mirrorTime (empty) && ! es::mirrorAmp (empty),
               "D17 the mirrors refuse an empty curve");
    }

    // --- the whole-curve commands -----------------------------------------
    {
        std::vector<upic::EnvPoint> quiet { { 0.0f, 0.25f }, { 0.5f, 0.5f }, { 1.0f, 0.4f } };
        check (es::normalize (quiet) && near (quiet[0].y, 0.5f)
               && near (quiet[1].y, 1.0f) && near (quiet[2].y, 0.8f),
               "D17 Normalize scales the curve so its peak is full gain");

        std::vector<upic::EnvPoint> silent (4, upic::EnvPoint { 0.0f, 0.0f });
        const auto silentBefore = silent;
        check (! es::normalize (silent) && samePoints (silent, silentBefore),
               "D17 Normalize leaves a silent curve alone");

        std::vector<upic::EnvPoint> smoothCurve { { 0.0f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 0.0f } };
        check (es::smooth (smoothCurve, 1) && near (smoothCurve[0].y, 0.0f)
               && near (smoothCurve[1].y, 0.5f) && near (smoothCurve[2].y, 0.0f)
               && near (smoothCurve[0].x, 0.0f) && near (smoothCurve[1].x, 0.5f)
               && near (smoothCurve[2].x, 1.0f),
               "D17 Smooth averages each interior point and keeps the ends");

        std::vector<upic::EnvPoint> twoPoint { { 0.0f, 0.0f }, { 1.0f, 1.0f } };
        const auto twoBefore = twoPoint;
        check (! es::smooth (twoPoint, 1) && samePoints (twoPoint, twoBefore),
               "D17 Smooth refuses a two-point curve");

        std::vector<upic::EnvPoint> scaled { { 0.0f, 1.0f }, { 0.5f, 0.5f }, { 1.0f, 0.0f } };
        check (es::scaleTime (scaled, 0.5f)
               && near (scaled[0].x, 0.0f) && near (scaled[1].x, 0.25f)
               && near (scaled[2].x, 0.5f)
               && near (scaled[0].y, 1.0f) && near (scaled[1].y, 0.5f),
               "D17 Scale time compresses the curve about its start");

        std::vector<upic::EnvPoint> late { { 0.0f, 1.0f }, { 0.5f, 0.5f }, { 1.0f, 0.0f } };
        check (es::scaleTime (late, 4.0f) && inside (late)
               && near (late[0].x, 0.0f) && near (late[1].x, 1.0f)
               && near (late[2].x, 1.0f),
               "D17 Scale time clamps to the envelope's life");

        std::vector<upic::EnvPoint> gain { { 0.0f, 1.0f }, { 0.5f, 0.5f }, { 1.0f, 0.2f } };
        check (es::scaleAmp (gain, 0.5f) && near (gain[0].y, 0.5f)
               && near (gain[1].y, 0.25f) && near (gain[2].y, 0.1f),
               "D17 Scale amp scales the gain about zero");

        std::vector<upic::EnvPoint> loud { { 0.0f, 1.0f }, { 0.5f, 0.5f }, { 1.0f, 0.0f } };
        check (es::scaleAmp (loud, 4.0f) && inside (loud)
               && near (loud[0].y, 1.0f) && near (loud[1].y, 1.0f)
               && near (loud[2].y, 0.0f),
               "D17 Scale amp clamps at full gain");

        std::vector<upic::EnvPoint> guard { { 0.0f, 1.0f }, { 1.0f, 0.0f } };
        const auto guardBefore = guard;
        check (! es::scaleTime (guard, 0.0f) && ! es::scaleTime (guard, -1.0f)
               && ! es::scaleAmp (guard, -1.0f)
               && samePoints (guard, guardBefore),
               "D17 the scale commands refuse a zero or negative factor");
    }

    // --- the editor: one transaction, one undo step ----------------------
    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);
    {
        check (mc.loadFromVar (juce::JSON::parse (
                   "{\"pages\":[{\"duration\":4.0,\"arcs\":[]}]}")),
               "D17 the editor rig's empty page loads");
    }

    auto& envEd = SelfTestAccess::envEditor (mc);
    auto& bank = SelfTestAccess::envelopesMut (mc);
    check (! bank.empty(), "D17 the editor rig has an envelope");
    const int envId = bank.empty() ? 0 : bank.front().id;
    SelfTestAccess::selectEnvelope (mc, envId);

    auto envNow = [&]() -> upic::Envelope*
    {
        for (auto& e : bank) if (e.id == envId) return &e;
        return nullptr;
    };

    {
        auto* genDecay = dynamic_cast<juce::Button*> (findNamed (mc, "envGenDecayBtn"));
        auto* genRamp = dynamic_cast<juce::Button*> (findNamed (mc, "envGenRampBtn"));
        auto* fitBtn = dynamic_cast<juce::Button*> (findNamed (mc, "envFitDecayBtn"));
        auto* smoothBtn = dynamic_cast<juce::Button*> (findNamed (mc, "envSmoothBtn"));
        auto* normBtn = dynamic_cast<juce::Button*> (findNamed (mc, "envNormalizeBtn"));
        auto* mirrorTimeBtn = dynamic_cast<juce::Button*> (findNamed (mc, "envMirrorTimeBtn"));
        auto* mirrorAmpBtn = dynamic_cast<juce::Button*> (findNamed (mc, "envMirrorAmpBtn"));
        auto* applyBtn = dynamic_cast<juce::Button*> (findNamed (mc, "envApplyScaleBtn"));
        auto* rate = dynamic_cast<juce::Slider*> (findNamed (mc, "envRateSlider"));
        auto* scaleTime = dynamic_cast<juce::Slider*> (findNamed (mc, "envScaleTimeSlider"));
        auto* scaleAmp = dynamic_cast<juce::Slider*> (findNamed (mc, "envScaleAmpSlider"));

        check (genDecay != nullptr && genRamp != nullptr && fitBtn != nullptr
               && smoothBtn != nullptr && normBtn != nullptr
               && mirrorTimeBtn != nullptr && mirrorAmpBtn != nullptr
               && applyBtn != nullptr && rate != nullptr
               && scaleTime != nullptr && scaleAmp != nullptr,
               "D17 the tools card owns its commands and factors");

        if (genDecay != nullptr && genRamp != nullptr && fitBtn != nullptr
            && smoothBtn != nullptr && normBtn != nullptr
            && mirrorTimeBtn != nullptr && mirrorAmpBtn != nullptr
            && applyBtn != nullptr && rate != nullptr
            && scaleTime != nullptr && scaleAmp != nullptr
            && envNow() != nullptr)
        {
            auto setCurve = [&] (std::vector<upic::EnvPoint> pts)
            {
                envNow()->points = std::move (pts);
            };

            // a generator: one transaction, one step
            const std::vector<upic::EnvPoint> start {
                { 0.0f, 1.0f }, { 0.5f, 0.25f }, { 1.0f, 0.5f } };
            setCurve (start);
            const int depth0 = mc.undoDepth();
            rate->setValue (4.0, juce::dontSendNotification);
            genDecay->onClick();
            const auto generated = envNow()->points;
            check (mc.undoDepth() == depth0 + 1
                   && samePointsNear (generated, es::generate<upic::EnvPoint> (
                          es::Generator::Decay, es::kGeneratedPoints, 4.0f)),
                   "D17 a generator is one undo step and rebuilds the curve",
                   juce::String (mc.undoDepth() - depth0));
            mc.undo();
            check (mc.undoDepth() == depth0 && samePoints (envNow()->points, start),
                   "D17 undo restores the exact curve before a generator");

            // the straight-line rate: Ramp is the same at any rate
            rate->setValue (0.0, juce::dontSendNotification);
            genRamp->onClick();
            check (samePointsNear (envNow()->points,
                                   es::generate<upic::EnvPoint> (es::Generator::Ramp,
                                                                 es::kGeneratedPoints)),
                   "D17 the Ramp button lays the straight line");
            mc.undo();
            check (samePoints (envNow()->points, start),
                   "D17 undo restores the curve before Ramp");

            // Fit decay: one transaction, one step
            rate->setValue (4.0, juce::dontSendNotification);
            fitBtn->onClick();
            auto fittedExpected = start;
            es::fitDecay (fittedExpected, 4.0f);
            const int afterFit = mc.undoDepth();
            check (afterFit == depth0 + 1 && samePointsNear (envNow()->points, fittedExpected),
                   "D17 Fit decay is one undo step and rewrites the interior");
            mc.undo();
            check (mc.undoDepth() == depth0 && samePoints (envNow()->points, start),
                   "D17 undo restores the exact curve before Fit decay");

            // The mirrors: each one transaction, one step
            mirrorTimeBtn->onClick();
            auto mirroredTime = start;
            es::mirrorTime (mirroredTime);
            check (mc.undoDepth() == depth0 + 1
                   && samePointsNear (envNow()->points, mirroredTime),
                   "D17 Mirror time is one undo step");
            mc.undo();
            check (mc.undoDepth() == depth0 && samePoints (envNow()->points, start),
                   "D17 undo restores the exact curve before Mirror time");

            mirrorAmpBtn->onClick();
            auto mirroredAmp = start;
            es::mirrorAmp (mirroredAmp);
            check (mc.undoDepth() == depth0 + 1
                   && samePointsNear (envNow()->points, mirroredAmp),
                   "D17 Mirror amp is one undo step");
            mc.undo();
            check (mc.undoDepth() == depth0 && samePoints (envNow()->points, start),
                   "D17 undo restores the exact curve before Mirror amp");

            // Smooth: one transaction, one step
            smoothBtn->onClick();
            auto smoothed = start;
            es::smooth (smoothed, 1);
            check (mc.undoDepth() == depth0 + 1
                   && samePointsNear (envNow()->points, smoothed)
                   && near (envNow()->points[0].y, 1.0f)
                   && near (envNow()->points[2].y, 0.5f),
                   "D17 Smooth is one undo step and keeps the curve's ends");
            mc.undo();
            check (mc.undoDepth() == depth0 && samePoints (envNow()->points, start),
                   "D17 undo restores the exact curve before Smooth");

            // Normalize: one transaction, one step
            const std::vector<upic::EnvPoint> quiet {
                { 0.0f, 0.5f }, { 0.5f, 0.25f }, { 1.0f, 0.25f } };
            setCurve (quiet);
            normBtn->onClick();
            check (mc.undoDepth() == depth0 + 1
                   && near (envNow()->points[0].y, 1.0f)
                   && near (envNow()->points[1].y, 0.5f)
                   && near (envNow()->points[2].y, 0.5f),
                   "D17 Normalize is one undo step and scales the curve to full gain");
            mc.undo();
            check (mc.undoDepth() == depth0 && samePoints (envNow()->points, quiet),
                   "D17 undo restores the exact curve before Normalize");

            // Scale: one transaction, one step
            setCurve (start);
            scaleTime->setValue (0.5, juce::dontSendNotification);
            scaleAmp->setValue (0.5, juce::dontSendNotification);
            applyBtn->onClick();
            auto scaled = start;
            es::scaleTime (scaled, 0.5f);
            es::scaleAmp (scaled, 0.5f);
            check (mc.undoDepth() == depth0 + 1
                   && samePointsNear (envNow()->points, scaled),
                   "D17 Apply scale is one undo step for both factors");
            mc.undo();
            check (mc.undoDepth() == depth0 && samePoints (envNow()->points, start),
                   "D17 undo restores the exact curve before Apply scale");

            // The existing presets still run through the same transaction.
            auto& perc = SelfTestAccess::envPercussivePreset (mc);
            perc.onClick();
            upic::Envelope expected;
            expected.presetPercussive();
            check (mc.undoDepth() == depth0 + 1
                   && samePoints (envNow()->points, expected.points),
                   "D17 the Percussive preset still applies in one step");
            mc.undo();
            check (mc.undoDepth() == depth0 && samePoints (envNow()->points, start),
                   "D17 undo restores the curve before the preset");

            // The envelope's format and codec are unchanged by the tools.
            const auto var = upic::envelopeToVar (*envNow());
            const auto back = upic::envelopeFromVar (var, envId);
            check (back.id == envNow()->id
                   && back.name == envNow()->name
                   && samePoints (back.points, envNow()->points),
                   "D17 the tools leave the envelope's format and codec unchanged");

            // Freehand editing after the tools: + still adds a point on the
            // curve.
            const int before = envEd.pointCount();
            const bool added = envEd.addPoint();
            check (added && envEd.pointCount() == before + 1
                   && (int) envNow()->points.size() == before + 1,
                   "D17 freehand point insertion still works after the tools");
        }
    }

    // --- the card, its opener and the controls ---------------------------
    {
        auto* opener = dynamic_cast<juce::Button*> (findNamed (mc, "envToolsBtn"));
        check (opener != nullptr && opener->isVisible(),
               "D17 the envelope editor has a visible compact opener");

        auto* popup = dynamic_cast<EnvelopeToolsPopup*> (findNamed (mc, "envToolsPopup"));
        check (popup != nullptr && ! popup->isVisible(),
               "D17 the envelope tools card starts closed");

        if (opener != nullptr && popup != nullptr)
        {
            opener->onClick();
            check (popup->isVisible()
                   && popup->getBounds() == mc.getLocalBounds(),
                   "D17 the opener shows the envelope tools card over the window");

            const auto card = popup->cardRect();
            check (! card.isEmpty()
                   && popup->getLocalBounds().contains (card),
                   "D17 the envelope tools card keeps the overlay card geometry");

            struct Expected
            {
                const char* name;
                const char* caption;
            };
            const Expected expected[] = {
                { "envGenDecayBtn", "Decay" },
                { "envGenRampBtn", "Ramp" },
                { "envGenSwellBtn", "Swell" },
                { "envFitDecayBtn", "Fit decay" },
                { "envSmoothBtn", "Smooth" },
                { "envNormalizeBtn", "Normalize" },
                { "envMirrorTimeBtn", "Mirror time" },
                { "envMirrorAmpBtn", "Mirror amp" },
                { "envApplyScaleBtn", "Apply scale" },
                { "envToolsDoneBtn", "Done" }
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
            check (missing == 0, "D17 the envelope tools card has every command",
                   missingList);
            check (wrong == 0, "D17 the envelope tools card's captions are its own",
                   wrongList);
            check (outside == 0,
                   "D17 every envelope tools control sits inside the card",
                   outsideList);
            check (nonAscii == 0,
                   "D17 the envelope tools card's words are ASCII",
                   nonAsciiList);

            auto* rate = dynamic_cast<juce::Slider*> (findNamed (*popup, "envRateSlider"));
            auto* st = dynamic_cast<juce::Slider*> (findNamed (*popup, "envScaleTimeSlider"));
            auto* sa = dynamic_cast<juce::Slider*> (findNamed (*popup, "envScaleAmpSlider"));
            check (rate != nullptr && st != nullptr && sa != nullptr
                   && card.contains (rate->getBounds())
                   && card.contains (st->getBounds())
                   && card.contains (sa->getBounds()),
                   "D17 the rate and scale factors sit inside the card");

            // Escape closes the card.
            const bool consumed = mc.keyPressed (
                juce::KeyPress (juce::KeyPress::escapeKey));
            check (consumed && ! popup->isVisible(),
                   "D17 Escape closes the envelope tools card");
            popup->setVisible (false);
        }
    }

    // --- the opener hides when the editor is too narrow -------------------
    {
        std::vector<upic::Envelope> envs (1);
        int selected = envs.front().id;
        EnvelopeEditor ed;
        ed.bind (&envs, &selected);

        ed.setBounds (0, 0, 200, 300);
        auto* narrowOpener = findNamed (ed, "envToolsBtn");
        check (narrowOpener != nullptr && ! narrowOpener->isVisible(),
               "D17 the opener hides on a narrow envelope editor");

        ed.setBounds (0, 0, 600, 300);
        check (narrowOpener != nullptr && narrowOpener->isVisible()
               && ed.getLocalBounds().contains (narrowOpener->getBounds()),
               "D17 the opener shows on a wide envelope editor");
    }
}
