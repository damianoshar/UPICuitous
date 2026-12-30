#pragma once

#include "ScoreView.h"

class CompositionTreePanel : public juce::Component
{
public:
    CompositionTreePanel();
    ~CompositionTreePanel() override;

    void setComposition (const guerrero::Composition* score);
    void resized() override;

    std::function<void (const std::vector<ScoreView::EventRef>&, bool)> onSelection;
    bool selectPathForTest (const juce::StringArray& path);
    void setIsolationForTest (bool on) { isolate.setToggleState (on, juce::sendNotificationSync); }

private:
    class Node;
    void selectionChanged();

    juce::TreeView tree;
    juce::ToggleButton isolate {"Show selected notes only"};
    std::unique_ptr<Node> root;
};
