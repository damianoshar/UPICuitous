/*
    UPICuitous - the overlay layout engine (refactoring wave R1.3).

    Expression-for-expression port of the three overlay cards that
    MainComponent::layoutOverlays() used to lay out. The rectangle helpers
    come from LayoutRect.h, which repeats the juce::Rectangle semantics
    (including the clamping) so the extraction cannot move a pixel.
*/

#include "OverlayLayoutEngine.h"
#include "UiMetrics.h"

#include <cmath>

namespace upic::layout
{
    namespace
    {
        int scaled (int dp, float scale) noexcept
        {
            return (int) std::lround ((float) dp * scale);
        }

        // The overlays' title rows are fixed, not scaled: they are the
        // frame's own title.
    }

    AudioOverlayLayout layoutAudioOverlay (const Rect& cardFrame, float scale)
    {
        AudioOverlayLayout out;
        Rect card = rect::reduced (cardFrame, ui_metrics::overlayContentPadX,
                                   ui_metrics::overlayContentPadY);
        rect::removeFromTop (card, ui_metrics::modalOverlayTitle);
        rect::removeFromTop (card, ui_metrics::rowGap);
        Rect btnRow = rect::removeFromBottom (card,
                                scaled (ui_metrics::overlayButtonRow, scale));
        rect::removeFromBottom (card, ui_metrics::rowGap);
        out.okButton = rect::reduced (rect::removeFromRight (btnRow,
                                scaled (ui_metrics::overlayAudioOkWidth, scale)), 2, 2);
        out.selector = card;
        return out;
    }

    SettingsOverlayLayout layoutSettingsOverlay (const Rect& cardFrame, float scale)
    {
        SettingsOverlayLayout out;
        Rect card = rect::reduced (cardFrame, ui_metrics::overlayContentPadX,
                                   ui_metrics::overlayContentPadY);
        rect::removeFromTop (card, ui_metrics::modalOverlayTitle);
        Rect btnRow = rect::removeFromBottom (card,
                                scaled (ui_metrics::overlayButtonRow, scale));
        rect::removeFromBottom (card, ui_metrics::rowGap);
        out.ok = rect::reduced (rect::removeFromRight (btnRow,
                                scaled (ui_metrics::overlayOkButtonWidth, scale)), 2, 2);
        rect::removeFromRight (btnRow, ui_metrics::sectionGap);
        out.apply = rect::reduced (rect::removeFromRight (btnRow,
                                scaled (ui_metrics::overlayApplyButtonWidth, scale)), 2, 2);

        // --- MIDI ---
        out.midiSection = rect::reduced (rect::removeFromTop (card, scaled (ui_metrics::listRow, scale)), 2, 2);
        {
            Rect devRow = rect::removeFromTop (card, scaled (ui_metrics::listButton, scale));
            out.midiDeviceLabel = rect::reduced (rect::removeFromLeft (devRow, scaled (76, scale)), 2, 2);
            out.midiDeviceBox = rect::reduced (rect::removeFromLeft (devRow, scaled (ui_metrics::listWidth, scale)), 2, 2);
            rect::removeFromTop (card, 2);

            Rect actRow = rect::removeFromTop (card, scaled (ui_metrics::listRow, scale));
            out.midiActivity = rect::reduced (rect::removeFromLeft (actRow, scaled (300, scale)), 2, 2);
            rect::removeFromTop (card, 2);

            Rect gainRow = rect::removeFromTop (card, scaled (ui_metrics::controlRow, scale));
            out.midiGainLabel = rect::reduced (rect::removeFromLeft (gainRow, scaled (76, scale)), 2, 2);
            out.midiLearnGain = rect::reduced (rect::removeFromLeft (gainRow, scaled (64, scale)), 2, 2);
            out.midiBindGain = rect::reduced (rect::removeFromLeft (gainRow, scaled (90, scale)), 2, 2);
            rect::removeFromTop (card, 2);

            Rect intervalRow = rect::removeFromTop (card, scaled (ui_metrics::controlRow, scale));
            out.midiIntervalLabel = rect::reduced (rect::removeFromLeft (intervalRow, scaled (76, scale)), 2, 2);
            out.midiLearnInterval = rect::reduced (rect::removeFromLeft (intervalRow, scaled (64, scale)), 2, 2);
            out.midiBindInterval = rect::reduced (rect::removeFromLeft (intervalRow, scaled (90, scale)), 2, 2);
            rect::removeFromTop (card, 2);

            Rect scrubRow = rect::removeFromTop (card, scaled (ui_metrics::controlRow, scale));
            out.midiScrubLabel = rect::reduced (rect::removeFromLeft (scrubRow, scaled (76, scale)), 2, 2);
            out.midiLearnScrub = rect::reduced (rect::removeFromLeft (scrubRow, scaled (64, scale)), 2, 2);
            out.midiBindScrub = rect::reduced (rect::removeFromLeft (scrubRow, scaled (90, scale)), 2, 2);
            rect::removeFromTop (card, 2);

            Rect transportRow = rect::removeFromTop (card, scaled (ui_metrics::controlRow, scale));
            out.midiTransportLabel = rect::reduced (rect::removeFromLeft (transportRow, scaled (76, scale)), 2, 2);
            out.midiLearnTransport = rect::reduced (rect::removeFromLeft (transportRow, scaled (64, scale)), 2, 2);
            out.midiBindTransport = rect::reduced (rect::removeFromLeft (transportRow, scaled (90, scale)), 2, 2);
        }

        rect::removeFromTop (card, ui_metrics::sectionGap);

        // --- OSC ---
        out.oscSection = rect::reduced (rect::removeFromTop (card, scaled (ui_metrics::listRow, scale)), 2, 2);
        out.oscStatus = rect::reduced (rect::removeFromTop (card, scaled (20, scale)), 2, 2);

        Rect onRow = rect::removeFromTop (card, scaled (ui_metrics::listButton, scale));
        out.oscOn = rect::reduced (rect::removeFromLeft (onRow, scaled (100, scale)), 2, 2);

        Rect portRow = rect::removeFromTop (card, scaled (ui_metrics::listButton, scale));
        out.oscPortLabel = rect::reduced (rect::removeFromLeft (portRow, scaled (76, scale)), 2, 2);
        out.oscPortSlider = rect::reduced (rect::removeFromLeft (portRow, scaled (180, scale)), 2, 2);

        Rect mcRow = rect::removeFromTop (card, scaled (ui_metrics::listButton, scale));
        out.oscMulticast = rect::reduced (rect::removeFromLeft (mcRow, scaled (100, scale)), 2, 2);
        out.oscGroupLabel = rect::reduced (rect::removeFromLeft (mcRow, scaled (46, scale)), 2, 2);
        out.oscGroupEdit = rect::reduced (rect::removeFromLeft (mcRow, scaled (150, scale)), 2, 2);
        out.oscMulticastPortLabel = rect::reduced (rect::removeFromLeft (mcRow, scaled (50, scale)), 2, 2);
        out.oscMulticastPortSlider = rect::reduced (mcRow, 2, 2);

        return out;
    }

    ClearOverlayLayout layoutClearOverlay (const Rect& cardFrame, float scale)
    {
        ClearOverlayLayout out;
        Rect card = rect::reduced (cardFrame, ui_metrics::overlayContentPadX,
                                   ui_metrics::overlayContentPadY);
        rect::removeFromTop (card, ui_metrics::modalOverlayTitle);
        Rect btnRow = rect::removeFromBottom (card,
                                scaled (ui_metrics::overlayClearButtonRow, scale));
        rect::removeFromBottom (card, ui_metrics::rowGap);
        out.cancel = rect::reduced (rect::removeFromRight (btnRow,
                                scaled (ui_metrics::overlayCancelWidth, scale)), 2, 2);
        rect::removeFromRight (btnRow, ui_metrics::sectionGap);
        out.confirm = rect::reduced (rect::removeFromRight (btnRow,
                                scaled (ui_metrics::overlayConfirmWidth, scale)), 2, 2);
        return out;
    }
}
