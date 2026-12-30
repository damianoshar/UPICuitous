#include "CompositionTreePanel.h"

#include <algorithm>
#include <map>
#include <set>

namespace {

using EventRefs = std::vector<ScoreView::EventRef>;

juce::String idText (guerrero::EventId id)
{
    return juce::String (std::to_string (id));
}

juce::String namedEntity (const char* kind, guerrero::EventId id, const std::string& name)
{
    auto label = juce::String (kind) + " " + idText (id);
    if (! name.empty())
        label << " " << name;
    return label;
}

} // namespace

class CompositionTreePanel::Node : public juce::TreeViewItem
{
public:
    Node (CompositionTreePanel& owner, juce::String title,
          EventRefs selection = {}, bool eventGroup = false)
        : panel (owner), name (std::move (title)),
          refs (std::move (selection)), showEvents (eventGroup) {}

    Node& add (juce::String title, EventRefs selection = {}, bool eventGroup = false)
    {
        auto* child = new Node (panel, std::move (title), std::move (selection), eventGroup);
        addSubItem (child);
        return *child;
    }

    juce::String getUniqueName() const override { return name; }
    bool mightContainSubItems() override { return getNumSubItems() != 0 || (showEvents && ! refs.empty()); }
    int getItemHeight() const override { return 23; }
    void paintItem (juce::Graphics& g, int width, int height) override
    {
        g.setColour (juce::Colours::white);
        g.drawFittedText (name, 4, 0, width - 8, height, juce::Justification::centredLeft, 1);
    }

    void itemOpennessChanged (bool isOpen) override
    {
        if (isOpen && showEvents && getNumSubItems() == 0)
            for (const auto& event : refs)
                add ((event.secondLayer ? "Second layer note " : "Note ") + idText (event.id), {event});
    }

    void itemSelectionChanged (bool isSelected) override
    {
        if (isSelected)
            panel.selectionChanged();
    }

    const EventRefs& eventRefs() const { return refs; }

private:
    CompositionTreePanel& panel;
    juce::String name;
    EventRefs refs;
    bool showEvents;
};

CompositionTreePanel::CompositionTreePanel()
{
    tree.setRootItemVisible (false);
    addAndMakeVisible (tree);
    isolate.onClick = [this] { selectionChanged(); };
    addAndMakeVisible (isolate);
}

CompositionTreePanel::~CompositionTreePanel()
{
    tree.setRootItem (nullptr);
}

void CompositionTreePanel::setComposition (const guerrero::Composition* score)
{
    const bool hadTreeSelection = tree.getSelectedItem (0) != nullptr;
    tree.setRootItem (nullptr);
    if (hadTreeSelection)
        selectionChanged();
    root = std::make_unique<Node> (*this, "Composition");
    if (score == nullptr)
    {
        root->add ("No composition");
        tree.setRootItem (root.get());
        return;
    }

    std::map<guerrero::CurveId, EventRefs> bySource;
    std::map<guerrero::EventId, EventRefs> bySequence;
    std::map<guerrero::EventId, const guerrero::MusicalEvent*> byId;
    for (const auto& event : score->events)
    {
        const ScoreView::EventRef ref {false, event.id};
        bySource[event.sourceCurveId].push_back (ref);
        byId.emplace (event.id, &event);
        if (event.rhythmicProvenance)
            bySequence[event.rhythmicProvenance->sequenceId].push_back (ref);
    }
    auto& geometry = root->add ("Curves and threads");
    for (const auto& envelope : score->envelopes)
        geometry.add (namedEntity ("Envelope", envelope.id, envelope.name),
                      bySource[envelope.id], true);
    for (const auto& seed : score->seeds)
        geometry.add (namedEntity ("Seed", seed.id, seed.name), bySource[seed.id], true);
    for (const auto& thread : score->threads)
        geometry.add (namedEntity ("Thread", thread.id, thread.name), bySource[thread.id], true);
    if (bySource.count (guerrero::kInvalidId) != 0)
        geometry.add ("Notes without a source curve", bySource[guerrero::kInvalidId], true);

    auto& rhythm = root->add ("Rhythmic sequences");
    for (const auto& [id, events] : bySequence)
        rhythm.add ("Sequence " + idText (id), events, true);

    auto& generated = root->add ("Generated passages");
    for (const auto& passage : score->generatorPassages)
    {
        EventRefs events;
        auto event = byId.lower_bound (passage.firstEventId);
        for (; event != byId.end() && event->first - passage.firstEventId < passage.eventCount; ++event)
            events.push_back ({false, event->first});
        generated.add (juce::String (passage.recipe.generatorId) + ", event " + idText (passage.firstEventId),
                       std::move (events), true);
    }
    auto& imported = root->add ("Station imports");
    for (const auto& station : score->stationImports)
    {
        EventRefs events;
        for (const auto& source : station.eventSources)
            if (const auto found = byId.find (source.first); found != byId.end())
                events.push_back ({false, found->first});
        imported.add (juce::String (station.sourceFile), std::move (events), true);
    }
    auto& layers = root->add ("Second layer");
    EventRefs secondLayer;
    for (const auto& note : score->secondLayer)
        secondLayer.push_back ({true, note.id});
    layers.add ("Poured notes", std::move (secondLayer), true);

    auto& form = root->add ("Form");
    const auto massEvents = [&] (const guerrero::SoundMass& mass)
    {
        EventRefs events;
        const auto end = mass.startTime + mass.duration;
        for (const auto thread : mass.threadIds)
            for (const auto& event : bySource[thread])
            {
                const auto& note = *byId.at (event.id);
                if (mass.startTime <= note.startTime && note.startTime < end)
                    events.push_back (event);
            }
        std::sort (events.begin(), events.end(), [] (const auto& a, const auto& b) { return a.id < b.id; });
        events.erase (std::unique (events.begin(), events.end()), events.end());
        return events;
    };
    std::map<guerrero::MassId, EventRefs> byMass;
    for (const auto& mass : score->masses)
        byMass.emplace (mass.id, massEvents (mass));
    for (const auto& section : score->sections)
    {
        std::set<guerrero::EventId> sectionIds;
        std::vector<std::pair<guerrero::MassId, EventRefs>> sectionMasses;
        const auto end = section.startTime + section.duration;
        for (const auto mass : section.massIds)
        {
            EventRefs notes;
            for (const auto& event : byMass[mass])
            {
                const auto& note = *byId.at (event.id);
                if (section.startTime <= note.startTime && note.startTime < end)
                {
                    sectionIds.insert (event.id);
                    notes.push_back (event);
                }
            }
            sectionMasses.emplace_back (mass, std::move (notes));
        }
        EventRefs sectionEvents;
        for (const auto id : sectionIds)
            sectionEvents.push_back ({false, id});
        auto& item = form.add (namedEntity ("Section", section.id, section.name), std::move (sectionEvents));
        for (auto& [mass, notes] : sectionMasses)
            item.add ("Mass " + idText (mass), std::move (notes), true);
    }
    for (const auto& mass : score->masses)
        form.add ("Mass " + idText (mass.id), byMass[mass.id], true);

    auto& operations = root->add ("Operations");
    const auto survivingNotes = [&byId] (const auto& ids)
    {
        EventRefs events;
        for (const auto id : ids)
            if (byId.count (id) != 0)
                events.push_back ({false, id});
        return events;
    };
    for (const auto& record : score->modulations)
        operations.add ("Modulation " + idText (record.id) + ", " + record.operation,
                        survivingNotes (record.affectedEvents), true);
    for (const auto& record : score->reductions)
        operations.add ("Reduction " + idText (record.id) + ", " + record.name,
                        survivingNotes (record.affectedEvents), true);

    tree.setRootItem (root.get());
    root->setOpen (true);
}

void CompositionTreePanel::selectionChanged()
{
    static const EventRefs empty;
    const auto* node = static_cast<const Node*> (tree.getSelectedItem (0));
    if (onSelection)
        onSelection (node != nullptr ? node->eventRefs() : empty, isolate.getToggleState());
}

bool CompositionTreePanel::selectPathForTest (const juce::StringArray& path)
{
    auto* node = root.get();
    if (node == nullptr || path.isEmpty())
        return false;
    for (const auto& name : path)
    {
        node->setOpen (true);
        Node* child = nullptr;
        for (int i = 0; i < node->getNumSubItems(); ++i)
        {
            auto* candidate = static_cast<Node*> (node->getSubItem (i));
            if (candidate->getUniqueName() == name)
            {
                child = candidate;
                break;
            }
        }
        if (child == nullptr)
            return false;
        node = child;
    }
    node->setSelected (true, true);
    return true;
}

void CompositionTreePanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    isolate.setBounds (area.removeFromTop (28));
    tree.setBounds (area);
}
