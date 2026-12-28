#include "VoiceDashboardPanel.h"

#include <algorithm>

namespace {

constexpr int kRowHeight = 64;

juce::String countText (int value, const juce::String& singular,
                        const juce::String& plural)
{
    return juce::String (value) + " " + (value == 1 ? singular : plural);
}

class VoiceRows : public juce::Component
{
public:
    void setStats (std::vector<compositionlab::VoiceStat> newStats,
                   int newSelectedVoice)
    {
        stats = std::move (newStats);
        selectedVoice = newSelectedVoice;
        repaint();
    }

    std::function<void (int)> onSelect;

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff1b1d24));

        if (stats.empty())
        {
            g.setColour (juce::Colours::grey);
            g.setFont (juce::Font (juce::FontOptions (13.0f)));
            g.drawText ("No voices in this document.",
                        getLocalBounds(), juce::Justification::centred, true);
            return;
        }

        int maxEvents = 1;
        for (const auto& stat : stats)
            maxEvents = std::max (maxEvents, stat.events);

        auto area = getLocalBounds();
        for (size_t i = 0; i < stats.size(); ++i)
        {
            const auto& stat = stats[i];
            auto row = area.removeFromTop (kRowHeight);
            const bool selected = stat.voice == selectedVoice;

            g.setColour (i % 2 == 0 ? juce::Colour (0xff21242c)
                                    : juce::Colour (0xff1e2028));
            if (selected)
                g.setColour (juce::Colour (0xff2d4463));
            g.fillRect (row);

            const auto accent = juce::Colour::fromHSV (
                std::fmod ((float) stat.voice * 0.13f, 1.0f), 0.55f, 0.95f, 1.0f);
            g.setColour (accent);
            g.fillRect (row.removeFromLeft (4));

            auto text = row.reduced (8, 4);
            auto top = text.removeFromTop (18);
            g.setColour (juce::Colours::white);
            g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
            g.drawText ("Voice " + juce::String (stat.voice),
                        top.removeFromLeft (90), juce::Justification::centredLeft,
                        false);

            g.setColour (juce::Colour (0xffb9c4d6));
            g.setFont (juce::Font (juce::FontOptions (12.0f)));
            g.drawText (juce::String (stat.events) + " ev"
                            + "  ·  " + countText (stat.rests, "rest", "rests")
                            + "  ·  " + countText (stat.chords, "chord", "chords"),
                        top, juce::Justification::centredRight, true);

            const auto range = compositionlab::voiceRangeText (stat);
            auto middle = text.removeFromTop (17);
            g.setColour (juce::Colour (0xffd7deea));
            g.drawText (range
                            + "   dyn " + juce::String (stat.meanDynamics, 2)
                            + "   " + juce::String (stat.density(), 2) + "/beat",
                        middle, juce::Justification::centredLeft, true);

            auto bottom = text.removeFromTop (15);
            juce::String materialsText;
            for (const int material : stat.materials)
                materialsText << (materialsText.isEmpty() ? "" : ", ")
                              << material;
            g.setColour (juce::Colour (0xff97a3b6));
            g.drawText ("materials " + (materialsText.isEmpty() ? juce::String ("-")
                                                                : materialsText)
                            + "   peak " + juce::String (stat.peakOverlap)
                            + "   span " + juce::String (stat.startBeat, 2)
                            + "-" + juce::String (stat.endBeat, 2),
                        bottom, juce::Justification::centredLeft, true);

            auto meter = text.removeFromBottom (4).withTrimmedRight (4);
            const float fraction = (float) stat.events / (float) maxEvents;
            g.setColour (juce::Colour (0xff313744));
            g.fillRect (meter);
            g.setColour (accent.withAlpha (0.85f));
            g.fillRect (meter.withWidth (meter.getWidth() * fraction));
        }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        const int index = event.y / kRowHeight;
        if (index < 0 || index >= (int) stats.size())
            return;
        const int voice = stats[(size_t) index].voice;
        selectedVoice = voice;
        repaint();
        if (onSelect)
            onSelect (voice);
    }

private:
    std::vector<compositionlab::VoiceStat> stats;
    int selectedVoice = -1;
};

} // anonymous namespace

VoiceDashboardPanel::VoiceDashboardPanel()
{
    summary.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    summary.setColour (juce::Label::textColourId, juce::Colour (0xffe6ebf5));
    summary.setText ("No document loaded.", juce::dontSendNotification);
    addAndMakeVisible (summary);

    detail.setFont (juce::Font (juce::FontOptions (11.5f)));
    detail.setColour (juce::Label::textColourId, juce::Colour (0xff8e9aad));
    addAndMakeVisible (detail);

    allButton.setTooltip ("Clear the score's voice filter");
    allButton.onClick = [this]
    {
        selectedVoice = -1;
        if (auto* rows = dynamic_cast<VoiceRows*> (viewport.getViewedComponent()))
            rows->setStats (stats, selectedVoice);
        updateDeleteButton();
        if (onVoiceSelected)
            onVoiceSelected (-1);
    };
    addAndMakeVisible (allButton);

    deleteButton.setTooltip (
        "Delete every event and rhythm grid of the selected voice");
    deleteButton.setEnabled (false);
    deleteButton.onClick = [this] { deleteSelectedVoice(); };
    addAndMakeVisible (deleteButton);

    hostMaterial.setFont (detail.getFont());
    hostMaterial.setColour (juce::Label::textColourId, detail.findColour (juce::Label::textColourId));
    addChildComponent (hostMaterial);
    addChildComponent (assignHostMaterial);
    addChildComponent (clearHostMaterial);
    assignHostMaterial.setTooltip ("Capture the Performance toolbar's current material for this voice");
    clearHostMaterial.setTooltip ("Follow the Performance toolbar's draw material for this voice");
    auto edit = [this] (bool capture)
    {
        if (editHostMaterial == nullptr || selectedVoice <= 0)
            return;
        const auto error = editHostMaterial (selectedVoice, capture);
        if (error.isNotEmpty())
            hostMaterial.setText (error, juce::dontSendNotification);
        else
            refreshHostMaterial();
    };
    assignHostMaterial.onClick = [edit] { edit (true); };
    clearHostMaterial.onClick = [edit] { edit (false); };

    auto rows = std::make_unique<VoiceRows>();
    rows->onSelect = [this] (int voice)
    {
        selectedVoice = voice;
        updateDeleteButton();
        if (onVoiceSelected)
            onVoiceSelected (voice);
    };
    viewport.setViewedComponent (rows.release(), true);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
}

void VoiceDashboardPanel::setComposition (
    const guerrero::Composition* newComposition)
{
    composition = newComposition;
    selectedVoice = -1;
    rebuild();
}

void VoiceDashboardPanel::setHostMaterials (std::function<juce::String (int)> describe,
                                             std::function<juce::String (int, bool)> edit)
{
    describeHostMaterial = std::move (describe);
    editHostMaterial = std::move (edit);
    const bool available = describeHostMaterial != nullptr && editHostMaterial != nullptr;
    hostMaterial.setVisible (available);
    assignHostMaterial.setVisible (available);
    clearHostMaterial.setVisible (available);
    refreshHostMaterial();
    resized();
}

void VoiceDashboardPanel::refreshHostMaterial()
{
    if (describeHostMaterial == nullptr)
        return;

    const bool selected = composition != nullptr && selectedVoice > 0;
    assignHostMaterial.setEnabled (selected);
    clearHostMaterial.setEnabled (selected);
    hostMaterial.setText (selected ? describeHostMaterial (selectedVoice)
                                   : juce::String ("Select a voice to set its Performance material."),
                          juce::dontSendNotification);
}

void VoiceDashboardPanel::setSelectedVoice (int voice)
{
    selectedVoice = voice;
    if (auto* rows = dynamic_cast<VoiceRows*> (viewport.getViewedComponent()))
        rows->setStats (stats, selectedVoice);
    updateDeleteButton();
}

int VoiceDashboardPanel::rowForVoiceForTest (int voice) const noexcept
{
    for (size_t i = 0; i < stats.size(); ++i)
        if (stats[i].voice == voice)
            return (int) i;
    return -1;
}

bool VoiceDashboardPanel::selectVoiceRowForTest (int row)
{
    if (row < 0 || row >= (int) stats.size())
        return false;
    auto* rows = viewport.getViewedComponent();
    if (rows == nullptr)
        return false;
    const auto voice = stats[(size_t) row].voice;
    const juce::Point<float> centre (10.0f, (float) (row * kRowHeight + kRowHeight / 2));
    const auto now = juce::Time::getCurrentTime();
    rows->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), centre,
        juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 0, 0, 0, 0, 0,
        rows, rows, now, centre, now, 1, false));
    return selectedVoice == voice;
}

void VoiceDashboardPanel::deleteSelectedVoice()
{
    if (selectedVoice < 0 || onDeleteVoice == nullptr)
        return;
    onDeleteVoice (selectedVoice);
}

bool VoiceDashboardPanel::deleteSelectedVoiceForTest()
{
    if (selectedVoice < 0 || onDeleteVoice == nullptr)
        return false;
    deleteSelectedVoice();
    return true;
}

void VoiceDashboardPanel::updateDeleteButton()
{
    deleteButton.setEnabled (composition != nullptr && selectedVoice >= 0);
    refreshHostMaterial();
}

void VoiceDashboardPanel::rebuild()
{
    stats = composition != nullptr
        ? compositionlab::computeVoiceStats (*composition)
        : std::vector<compositionlab::VoiceStat>();

    int rests = 0, chords = 0, chordPitches = 0;
    for (const auto& stat : stats)
    {
        rests += stat.rests;
        chords += stat.chords;
        chordPitches += stat.chordPitches;
    }

    summary.setText (composition == nullptr
                         ? "No document loaded."
                         : compositionlab::describeVoiceStats (stats),
                     juce::dontSendNotification);
    detail.setText (composition == nullptr
                        ? "Open or create a composition."
                        : countText (rests, "rest", "rests") + " · "
                              + countText (chords, "chord", "chords") + " ("
                              + countText (chordPitches, "extra pitch",
                                           "extra pitches")
                              + ") · "
                              + countText ((int) composition->secondLayer.size(),
                                           "second-layer event",
                                           "second-layer events"),
                    juce::dontSendNotification);

    if (auto* rows = dynamic_cast<VoiceRows*> (viewport.getViewedComponent()))
    {
        rows->setStats (stats, selectedVoice);
        rows->setSize (viewport.getMaximumVisibleWidth(),
                       juce::jmax (1, (int) stats.size()) * kRowHeight);
    }
    updateDeleteButton();
    resized();
}

void VoiceDashboardPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    summary.setBounds (area.removeFromTop (20));
    detail.setBounds (area.removeFromTop (16));
    if (hostMaterial.isVisible())
    {
        hostMaterial.setBounds (area.removeFromTop (20));
        auto materialButtons = area.removeFromTop (26);
        assignHostMaterial.setBounds (materialButtons.removeFromLeft (153).reduced (0, 1));
        materialButtons.removeFromLeft (6);
        clearHostMaterial.setBounds (materialButtons.removeFromLeft (104).reduced (0, 1));
    }
    auto bottom = area.removeFromBottom (26);
    allButton.setBounds (bottom.removeFromLeft (150).reduced (0, 1));
    deleteButton.setBounds (bottom.removeFromRight (120).reduced (0, 1));
    area.removeFromTop (6);
    viewport.setBounds (area);
    if (auto* rows = dynamic_cast<VoiceRows*> (viewport.getViewedComponent()))
        rows->setSize (viewport.getMaximumVisibleWidth(),
                       juce::jmax (1, (int) stats.size()) * kRowHeight);
}

void VoiceDashboardPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff191b21));
}
