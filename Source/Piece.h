#pragma once

#include "ExactValue.h"
#include <JuceHeader.h>
#include <map>
#include <vector>

#include "AmplitudeTable.h"
#include "Channel.h"
#include "Envelope.h"
#include "GuerreroImport.h"
#include "Page.h"
#include "Performance.h"
#include "Sample.h"
#include "Tuning.h"
#include "Waveform.h"

namespace upic
{
    //================ the piece as a self-contained model (M28) ================
    //
    // The saver used to build the piece's JSON - and with it the base64 of
    // every sample - on the message thread, while holding the model lock: a
    // 30 MB piece froze the window for a moment, and the audio thread waited
    // for the lock. The model is captured on the message thread instead (a
    // copy: the sample audio is shared, so the copy is eight pointers), and
    // the worker builds the JSON from the copy.
    //
    // R4.1: this is the piece as *data*. How it reaches a file, and how it
    // comes back, is the edge's business (Source/PieceCodec.h) - the same
    // split every other type in the app got in R2.
    struct PieceModel
    {
        std::vector<Waveform>   waveforms;
        std::vector<Envelope>   envelopes;
        // WP2: the amplitude conversion tables (their own bank; the arcs
        // name one with amplitudeTableId).
        std::vector<AmplitudeTable> amplitudeTables;
        // WP4: the performance sequences (piece-level: a sequence can move
        // across pages).
        std::vector<PerformanceSequence> sequences;
        // WP6: the mixer channels (empty = the legacy stereo path).
        std::vector<Channel> channels;
        int nextChannelId = 1;
        std::vector<SampleSlot> sampleSlots;
        std::vector<Page>       pages;
        std::map<std::int64_t, GuerreroHostMaterial> guerreroVoiceMaterials;
        int  currentPage = 0;
        bool seqPages = false;
        bool recordPressure = false;
        bool scrubAudition = true;
        bool muteWhileDragging = true;
        int  dragSmoothMs = 20;
        int  scrubGrainMs = 20;
        int  sampleGrainMs = 40;
        int  liveGrainMs = 40;
        bool sieveOn = false;
        int  sieveM = 12;
        std::vector<int> sieveR;
        double stickiness = 1.0;
        double timeGrid = 0.0;
        float masterGain = 0.8f;
        // R4.1: a negative mode means "the document did not carry one" - an
        // old piece has no mode field, and the session keeps the mode it
        // has. A piece that is saved always has a mode (the engine's).
        int  samplePitchMode = 0;
        int  livePitchMode = 0;
        // M4: the tuning the piece is drawn in. The arcs hold frequencies,
        // so the tuning does not change what is played - it changes what
        // the drawing snaps to, and it travels with the piece so the piece
        // is edited the way it was drawn.
        Tuning tuning;
        // WP9: the workspace layout - the pages the workspace's canvases
        // show and the split of the canvas area. Empty = the single canvas
        // (the ordinary view).
        std::vector<int> workspacePages;
        double workspaceSplit = 0.5;

        // The whole-model comparison the command dispatcher closes with: the
        // undo step is booked only when the piece as it stands differs from
        // the piece the command captured, so a field missed here would book
        // no step for an edit that wrote it. The exhaustiveness this needs is
        // the undo snapshot's own - a field capturePieceModel() misses is a
        // field undo already loses - and the model-equality check mutates
        // every field of every bank to hold the rule in place.
        bool operator== (const PieceModel& other) const
        {
            return waveforms == other.waveforms && envelopes == other.envelopes
                && amplitudeTables == other.amplitudeTables
                && sequences == other.sequences && channels == other.channels
                && nextChannelId == other.nextChannelId
                && sampleSlots == other.sampleSlots && pages == other.pages
                && guerreroVoiceMaterials == other.guerreroVoiceMaterials
                && currentPage == other.currentPage && seqPages == other.seqPages
                && recordPressure == other.recordPressure
                && scrubAudition == other.scrubAudition
                && muteWhileDragging == other.muteWhileDragging
                && dragSmoothMs == other.dragSmoothMs
                && scrubGrainMs == other.scrubGrainMs
                && sampleGrainMs == other.sampleGrainMs
                && liveGrainMs == other.liveGrainMs && sieveOn == other.sieveOn
                && sieveM == other.sieveM && sieveR == other.sieveR
                && upic::exactlyEqual (stickiness, other.stickiness) && upic::exactlyEqual (timeGrid, other.timeGrid)
                && upic::exactlyEqual (masterGain, other.masterGain)
                && samplePitchMode == other.samplePitchMode
                && livePitchMode == other.livePitchMode && tuning == other.tuning
                && workspacePages == other.workspacePages
                && upic::exactlyEqual (workspaceSplit, other.workspaceSplit);
        }
        bool operator!= (const PieceModel& other) const { return ! (*this == other); }
    };
}
