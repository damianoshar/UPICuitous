#pragma once

//==============================================================================
// The engine's cursor checks (R8.3).
//
// The cursor render path.
//
// The checks are unchanged; the split only groups them by behaviour.
// The owning .cpp stays the one translation unit the Android source list
// names, so the split is header-only.

#include <JuceHeader.h>
#include "../MainComponent.h"
#include "SelfTest.h"
#include <cstdint>
#include <cstring>
#include "../AllocCounter.h"
#include "../PageCodec.h"


void upic::runCursorPathChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 6a-14. v1.33.4 (U6, option C): the cursor render path. The render
    //     walks the samples of a block in order, so the arc's segment and
    //     the envelope's segment can be followed instead of searched for
    //     every sample. The cursor must give exactly the same answers as
    //     the binary search - forwards, backwards (the transport can be
    //     reversed) and across the segment boundaries.
    {
        upic::Arc a;
        for (int k = 0; k < 40; ++k)
            // a wiggly curve: a straight line in the log domain would
            // hide a wrong segment (the interpolation would land on the
            // same line anyway)
            a.points.push_back ({ (double) k * 0.25,
                                  100.0 * std::pow (2.0, (double) (k % 7)
                                                    + 0.5 * std::sin ((double) k)),
                                  (float) (k % 5) / 4.0f });

        // forwards
        {
            upic::Arc::PitchCursor c;
            double worstF = 0.0, worstI = 0.0;
            for (int k = 0; k <= 1000; ++k)
            {
                const double tSec = 0.01 + (double) k * 0.0099;
                worstF = juce::jmax (worstF, std::abs (a.freqAt (tSec, c) - a.freqAt (tSec)));
                worstI = juce::jmax (worstI, std::abs ((double) a.intensityAt (tSec, c)
                                                       - (double) a.intensityAt (tSec)));
            }
            check (worstF < 1e-9, "the cursor's pitch is the searched pitch",
                   juce::String (worstF));
            check (worstI < 1e-6, "the cursor's intensity is the searched intensity",
                   juce::String (worstI));
        }

        // backwards - the transport can be reversed, so the cursor has to
        // walk the segments back
        {
            upic::Arc::PitchCursor c;
            double worstF = 0.0, worstI = 0.0;
            for (int k = 1000; k >= 0; --k)
            {
                const double tSec = 0.01 + (double) k * 0.0099;
                worstF = juce::jmax (worstF, std::abs (a.freqAt (tSec, c) - a.freqAt (tSec)));
                worstI = juce::jmax (worstI, std::abs ((double) a.intensityAt (tSec, c)
                                                       - (double) a.intensityAt (tSec)));
            }
            check (worstF < 1e-9, "the cursor's pitch follows the segment backwards too",
                   juce::String (worstF));
            check (worstI < 1e-6, "the cursor's intensity follows the segment backwards too",
                   juce::String (worstI));
        }

        // the envelope's own lookup
        {
            upic::Envelope e;
            e.points = { { 0.0f, 0.0f }, { 0.3f, 1.0f }, { 0.7f, 0.4f }, { 1.0f, 0.0f } };
            float worst = 0.0f;
            for (int pass = 0; pass < 2; ++pass)
            {
                upic::SegmentCursor c;
                worst = 0.0f;
                for (int k = 0; k <= 1000; ++k)
                {
                    const int kk = (pass == 0) ? k : 1000 - k;
                    const float x = (float) kk / 1000.0f;
                    worst = juce::jmax (worst, std::abs (e.valueAt (x, c) - e.valueAt (x)));
                }
                check (worst < 1e-6f,
                       pass == 0 ? "the cursor's envelope is the searched envelope"
                                 : "the envelope's cursor follows the segment backwards too",
                       juce::String (worst, 8));
            }
        }
    }

}

