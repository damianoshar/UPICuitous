#include "PluginSession.h"
#include "MainComponent.h"
#include "PieceCodec.h"

namespace upic
{
    namespace
    {
        class EditorContent final : public PluginPresentation
        {
        public:
            explicit EditorContent (std::shared_ptr<ApplicationAudio> audio)
                : main (true, std::move (audio)) {}

            juce::Component& content() override { return main; }
            juce::String save() override { return main.pieceStateText(); }
            void prepare (int block, double rate) override { main.prepareToPlay (block, rate); }
            void release() override { main.releaseResources(); }

            void restore (const juce::var& value) override
            {
                juce::Component::SafePointer<MainComponent> safe (&main);
                auto* messages = juce::MessageManager::getInstanceWithoutCreating();
                if (messages && ! messages->isThisTheMessageThread())
                    messages->callAsync ([safe, value] { PluginSession::applyState (safe, value); });
                else
                    PluginSession::applyState (safe, value);
            }

            MainComponent main;
        };
    }

    std::unique_ptr<PluginPresentation> makePresentation (std::shared_ptr<ApplicationAudio> audio,
                                                         const PieceModel& piece, std::function<void (int)> latency)
    {
        auto view = std::make_unique<EditorContent> (std::move (audio));
        view->main.onLatencyChanged = std::move (latency);
        view->main.commitPieceModel (piece, {}, true);
        view->main.markPieceSaved();
        return view;
    }
}
