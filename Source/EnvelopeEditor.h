#pragma once
#include <JuceHeader.h>
#include "UpicModel.h"
#include "CanvasTheme.h"
#include "PlotTheme.h"
#include "TextTheme.h"
#include "TypeTheme.h"   // R5.26: the app's typography, at an edge of its own
#include "CurvePlot.h"
#include "UiMetrics.h"        // P3: the width roles the layout and the paint share
#include "UpicButtonIcons.h"  // P3: the named control roles
#include <algorithm>
#include <functional>

// Drawable amplitude envelope editor: x = 0..1 (arc lifetime), y = 0..1 gain.
//
// v1.24 (wave 21): the points are edited with the two header buttons:
//   +  adds a point - at the spot last tapped on the curve, else after the
//      selected point, else in the widest gap. The new point sits on the
//      current curve, so the shape only changes when you drag it.
//   -  removes the selected point(s) (any point, but two must remain).
// Tapping a dot selects it (and starts a drag); tapping elsewhere in the plot
// places the insertion marker. Ctrl/Cmd/Shift-click adds or removes a point
// from the selection, and dragging any selected point moves the whole group.
// The old mouse shortcuts still work: double-click adds at the cursor,
// right-click deletes the nearest point.
class EnvelopeEditor : public juce::Component
{
public:
    EnvelopeEditor()
    {
        // P10: this editor is a plot.
        upic::buttonIcons::declareSurfaceRole (*this,
            upic::ui_metrics::surface_roles::plot);
        addBtn.setName("envPointAddBtn");
        delBtn.setName("envPointDelBtn");
        addBtn.setButtonText("+");
        delBtn.setButtonText("-");
        // P3: the two point buttons are symbol buttons - their captions are
        // marks, not words - so they name that role for themselves.
        upic::buttonIcons::declareRole (addBtn,
            upic::ui_metrics::control_roles::symbolButton);
        upic::buttonIcons::declareRole (delBtn,
            upic::ui_metrics::control_roles::symbolButton);
        addBtn.setTooltip("Add a point - tap the curve first to place it");
        delBtn.setTooltip("Remove the selected point(s)");
        addBtn.onClick = [this] {
            // v1.33.4 (L15, part 2): the undo transaction
            if (onEditStart && ! onEditStart()) return;
            if (addPoint()) notify();
            if (onEditEnd) onEditEnd();
        };
        delBtn.onClick = [this] {
            if (onEditStart && ! onEditStart()) return;
            if (removePoint()) notify();
            if (onEditEnd) onEditEnd();
        };
        addAndMakeVisible(addBtn);
        addAndMakeVisible(delBtn);

        // D17: the compact opener for the envelope's shape tools. It sits in
        // the header beside the point buttons - a third slot - and hides
        // when the editor cannot hold three slots and the title with them.
        envToolsBtn.setName("envToolsBtn");
        envToolsBtn.setTooltip("Envelope tools: generators, mirrors and whole-curve commands");
        envToolsBtn.onClick = [this]
        {
            if (onOpenTools != nullptr) onOpenTools();
        };
        addAndMakeVisible(envToolsBtn);
        envToolsBtn.setVisible(false);
    }

    void bind(std::vector<upic::Envelope>* e, int* sel, std::function<void()> changed = nullptr)
    {
        envs = e; selected = sel; onChange = changed;
        clearSelection(); candX = -1.0f; dragBase.clear();
        updateButtons();
        repaint();
    }

    // audio thread reads points under this lock — see ScoreEditor::setModelLock
    void setModelLock(juce::CriticalSection* l) { modelLock = l; }

    // v1.33.4 (L15, part 2): the undo transaction - the owner keeps the
    // state from before the edit. F3: it may also fork a shared envelope
    // first, and return false to cancel the edit (the bank is full).
    void setOnEditStart(std::function<bool()> cb) { onEditStart = std::move(cb); }
    void setOnEditEnd(std::function<void()> cb) { onEditEnd = std::move(cb); }
    // F3: the header buttons and the preset buttons use the same transaction
    // (and the same fork) as the curve itself.
    bool beginEdit() { return onEditStart ? onEditStart() : true; }
    void endEdit() { if (onEditEnd) onEditEnd(); }

    // D17: the owner opens the envelope tools card from the header's
    // compact opener.
    void setOnOpenTools(std::function<void()> cb) { onOpenTools = std::move(cb); }

    // --- the point API (the buttons and the selftest use the same calls) ---

    int pointCount() const
    {
        auto* e = current();
        return e != nullptr ? (int) e->points.size() : 0;
    }
    upic::EnvPoint pointAt(int i) const
    {
        auto* e = current();
        if (e == nullptr || i < 0 || i >= (int) e->points.size()) return { 0.0f, 0.0f };
        return e->points[(size_t) i];
    }
    int selectedPoint() const { return selIdxs.empty() ? -1 : selIdxs.front(); }
    const std::vector<int>& selectedPoints() const { return selIdxs; }

    // Select one point. `additive` toggles it in/out of the current selection
    // (the mouse uses this for Ctrl/Cmd/Shift-click).
    void selectPoint(int i, bool additive = false)
    {
        const int n = pointCount();
        if (i < 0 || i >= n)
        {
            if (! additive) clearSelection();
            updateButtons();
            repaint();
            return;
        }
        if (additive)
        {
            const auto it = std::find(selIdxs.begin(), selIdxs.end(), i);
            if (it != selIdxs.end()) selIdxs.erase(it);
            else selIdxs.push_back(i);
        }
        else
        {
            selIdxs.clear();
            selIdxs.push_back(i);
        }
        candX = -1.0f;
        updateButtons();
        repaint();
    }

    // Replace the selection with exactly these points (selftest / automation).
    void selectPoints(const std::vector<int>& ids)
    {
        selIdxs.clear();
        const int n = pointCount();
        for (int i : ids)
            if (i >= 0 && i < n && ! isSelected(i)) selIdxs.push_back(i);
        candX = -1.0f;
        updateButtons();
        repaint();
    }

    // The tap-to-place spot: the x where + inserts next (-1 = none).
    void placePointAt(float x)
    {
        candX = juce::jlimit(0.0f, 1.0f, x);
        clearSelection();
        updateButtons();
        repaint();
    }
    float insertionPoint() const { return candX; }

    // The + action. Returns true when a point was inserted.
    bool addPoint()
    {
        auto* env = current();
        if (env == nullptr || (int) env->points.size() >= kMaxPoints) return false;

        const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
        const int n = (int) env->points.size();
        float x = 0.5f;
        const int primary = selectedPoint();

        if (candX >= 0.0f)
            x = candX;
        else if (primary >= 0 && primary < n)
        {
            // halfway to the next point; the last point splits the gap before it
            if (primary == n - 1)
                x = (env->points[(size_t) (n - 2)].x + env->points[(size_t) n - 1].x) * 0.5f;
            else
                x = (env->points[(size_t) primary].x + env->points[(size_t) primary + 1].x) * 0.5f;
        }
        else
        {
            // nothing selected: split the widest gap (a "densify" press)
            float widest = -1.0f;
            for (int i = 0; i + 1 < n; ++i)
            {
                const float w = env->points[(size_t) i + 1].x - env->points[(size_t) i].x;
                if (w > widest) { widest = w; x = env->points[(size_t) i].x + w * 0.5f; }
            }
        }

        x = juce::jlimit(0.0f, 1.0f, x);
        const upic::EnvPoint p { x, env->valueAt(x) };   // on the curve: no jump
        auto ins = std::upper_bound(env->points.begin(), env->points.end(), p,
                                    [](const upic::EnvPoint& a, const upic::EnvPoint& b){ return a.x < b.x; });
        const int newIndex = (int) (ins - env->points.begin());
        env->points.insert(ins, p);
        selIdxs.clear();
        selIdxs.push_back(newIndex);
        candX = -1.0f; dragBase.clear();
        updateButtons();
        repaint();
        return true;
    }

    // The - action. Returns true when at least one point was removed.
    bool removePoint()
    {
        auto* env = current();
        if (env == nullptr || selIdxs.empty()) return false;
        const int n = (int) env->points.size();
        const int canRemove = n - 2;   // the curve needs its two ends
        if (canRemove <= 0) return false;

        const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
        auto indices = selIdxs;
        std::sort(indices.begin(), indices.end(), std::greater<int>());
        if ((int) indices.size() > canRemove) indices.resize((size_t) canRemove);
        for (int idx : indices)
            if (idx >= 0 && idx < (int) env->points.size())
                env->points.erase(env->points.begin() + idx);

        clearSelection(); candX = -1.0f; dragBase.clear();
        updateButtons();
        repaint();
        return true;
    }

    void paint(juce::Graphics& g) override
    {
        updateButtons();   // a preset applied elsewhere may have changed the count
        g.fillAll (upic::uiBackground());
        auto r = getLocalBounds().toFloat();
        g.setColour(juce::Colour(upic::plot_theme::look().heading));
        g.setFont (upic::type_theme::font (upic::type_theme::look().editorHeading));
        const upic::Envelope* e = current();
        g.drawSingleLineText("ENVELOPE"
                             + (e != nullptr ? "   " + juce::String((int) e->points.size()) + " pts"
                                             : juce::String()),
                             (int) r.getX() + 6, (int) r.getY() + 17);

        auto plot = plotRect();
        g.setColour(juce::Colour(upic::canvas_theme::look().inspector.fill)); g.fillRect(plot);
        g.setColour(juce::Colour(upic::canvas_theme::look().inspector.border)); g.drawRect(plot, upic::canvas_theme::look().borderWidth);

        if (e == nullptr) return;

        // filled curve
        juce::Path p;
        p.startNewSubPath(plot.getX(), plot.getBottom());
        for (int i = 0; i <= 200; ++i)
        {
            float t = (float) i / 200.0f;
            float v = e->valueAt(t);
            p.lineTo(toPixel({ t, v }, plot));
        }
        p.lineTo(plot.getRight(), plot.getBottom());
        p.closeSubPath();
        g.setColour(e->colour.withAlpha(0.3f)); g.fillPath(p);

        // line
        juce::Path l; bool f = true;
        for (int i = 0; i <= 200; ++i)
        {
            float t = (float) i / 200.0f;
            float v = e->valueAt(t);
            juce::Point<float> q = toPixel({ t, v }, plot);
            if (f) { l.startNewSubPath(q); f = false; } else l.lineTo(q);
        }
        g.setColour(e->colour); g.strokePath(l, juce::PathStrokeType(1.8f));

        // points (selected points keep a ring so - has an obvious target)
        for (size_t i = 0; i < e->points.size(); ++i)
        {
            auto q = toPixel(e->points[i], plot);
            const bool isSel = isSelected((int) i);
            g.setColour(isSel ? juce::Colour(upic::text_theme::look().strong)
                              : e->colour.brighter(0.4f));
            g.fillEllipse(q.x - 4, q.y - 4, 8, 8);
            g.setColour(juce::Colour(upic::text_theme::look().onAccent).withAlpha(0.6f));
            g.drawEllipse(q.x - 4, q.y - 4, 8, 8, 1.0f);
            if (isSel)
            {
                g.setColour(juce::Colour(upic::text_theme::look().strong));
                g.drawEllipse(q.x - 7, q.y - 7, 14, 14, 1.5f);
            }
        }

        // the tap-to-place marker (where + will insert)
        if (candX >= 0.0f)
        {
            auto q = toPixel({ candX, e->valueAt(candX) }, plot);
            g.setColour(juce::Colour(upic::text_theme::look().strong).withAlpha(0.85f));
            g.drawEllipse(q.x - 5, q.y - 5, 10, 10, 1.2f);
            g.drawLine(q.x, q.y - 9, q.x, q.y + 9, 1.0f);
        }

        g.setColour(juce::Colour(upic::plot_theme::look().caption)); g.setFont (upic::type_theme::font (upic::type_theme::look().editorCaption));
        g.drawSingleLineText(e->name + "  [" + juce::String(e->id) + "]", (int)plot.getX() + 6, (int)plot.getBottom() - 6);
    }

    void resized() override
    {
        auto top = getLocalBounds().removeFromTop(kHeaderH);
        // P3: the two point buttons are symbol buttons - their captions are
        // marks, not words - so they play the icon-only role's width.
        const int w = upic::ui_metrics::width_roles::iconOnlyButton;
        addBtn.setBounds(top.removeFromRight(w).reduced(1, 2));
        delBtn.setBounds(top.removeFromRight(w).reduced(1, 2));

        // D17: the tools opener takes a third slot, left of the two point
        // buttons. It hides when the header cannot hold three slots and the
        // title beside them.
        const bool fits = getWidth() >= w * 3 + 120;
        envToolsBtn.setVisible(fits);
        if (fits)
            envToolsBtn.setBounds(top.removeFromRight(w).reduced(1, 2));
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        auto plot = plotRect();
        if (!plot.contains(e.position)) return;
        auto* env = current(); if (!env) return;
        const bool right = e.mods.isRightButtonDown();
        const bool additive = e.mods.isCommandDown() || e.mods.isShiftDown()
                              || e.mods.isCtrlDown();
        const int hit = nearest(e.position, plot, right ? 12.0f : 10.0f);
        // F3 (2026-11-17): the owner may fork a shared envelope before the
        // first point moves. Only a real edit does that - a tap on the curve
        // just places the insertion spot, and an additive click that only
        // deselects changes no point (a fork there would be an undo step and
        // a new envelope for nothing). The fork has to happen before the
        // model lock and before `current()`: it appends to the envelope
        // vector (which may reallocate) and takes dataLock itself.
        const bool willEdit = right ? (hit >= 0 && env->points.size() > 2)
                                    : (hit >= 0 && (! additive || ! isSelected (hit)));
        if (willEdit && onEditStart && ! onEditStart()) return;
        if (willEdit)
        {
            env = current(); // the fork replaced the one we were looking at
            if (!env) return;
        }
        const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
        if (right)
        {
            if (hit >= 0 && env->points.size() > 2)
            {
                env->points.erase(env->points.begin() + hit);
                sortPts(env);
                clearSelection(); candX = -1.0f;
                dragBase.clear();
                updateButtons();
                notify();
            }
            return;
        }
        int idx = hit;
        if (idx >= 0)
        {
            if (additive)
            {
                const auto it = std::find(selIdxs.begin(), selIdxs.end(), idx);
                if (it != selIdxs.end()) selIdxs.erase(it);
                else selIdxs.push_back(idx);
                candX = -1.0f;
                if (isSelected(idx)) beginDrag(env, e.position);
                else { dragBase.clear(); }
            }
            else
            {
                if (! isSelected(idx))
                {
                    selIdxs.clear();
                    selIdxs.push_back(idx);
                }
                candX = -1.0f;
                beginDrag(env, e.position);
            }
        }
        else
        {
            // a tap on the curve: place the insertion spot, drop the selection
            dragBase.clear();
            if (! additive) clearSelection();
            candX = upic::curve_plot::normX (curvePlot (plot), e.position.x);
        }
        updateButtons();
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        auto* env = current(); if (!env || dragBase.empty()) return;
        auto plot = plotRect();
        const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);

        const float dx = upic::curve_plot::deltaX (curvePlot (plot), e.position.x, dragStartPos.x);
        const float dy = upic::curve_plot::deltaY (curvePlot (plot), e.position.y, dragStartPos.y);
        auto items = dragBase;
        for (auto& item : items)
        {
            if (! item.sel) continue;
            item.p.x = juce::jlimit(0.0f, 1.0f, item.p.x + dx);
            item.p.y = juce::jlimit(0.0f, 1.0f, item.p.y + dy);
            if (item.pinFirst) item.p.x = 0.0f;
            if (item.pinLast)  item.p.x = 1.0f;
        }
        std::stable_sort(items.begin(), items.end(),
                         [](const DragItem& a, const DragItem& b){ return a.p.x < b.p.x; });

        env->points.clear();
        selIdxs.clear();
        for (size_t i = 0; i < items.size(); ++i)
        {
            env->points.push_back(items[i].p);
            if (items[i].sel) selIdxs.push_back((int) i);
        }
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (! dragBase.empty()) { dragBase.clear(); notify(); }
        // v1.33.4 (L15, part 2): the edit is over - the owner keeps the
        // state from before it as an undo step.
        if (onEditEnd) onEditEnd();
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        auto plot = plotRect();
        if (!plot.contains(e.position)) return;
        auto* env = current(); if (!env) return;
        if ((int) env->points.size() >= kMaxPoints) return;
        // F3 (2026-11-17): a double-click inserts a point - a real edit, so
        // it forks a shared envelope and opens its own undo transaction
        // (the same rule as the + button).
        if (onEditStart && ! onEditStart()) return;
        env = current(); if (!env) return; // the fork may have replaced it
        const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
        upic::EnvPoint p{
            upic::curve_plot::normX (curvePlot (plot), e.position.x),
            upic::curve_plot::normY (curvePlot (plot), e.position.y)
        };
        auto ins = std::upper_bound(env->points.begin(), env->points.end(), p,
                                    [](const upic::EnvPoint& a, const upic::EnvPoint& b){ return a.x < b.x; });
        const int newIndex = (int) (ins - env->points.begin());
        env->points.insert(ins, p);
        selIdxs.clear();
        selIdxs.push_back(newIndex);
        candX = -1.0f; dragBase.clear();
        updateButtons();
        notify();
    }

private:
    static constexpr int kMaxPoints = 32;   // plenty for a long arc, cheap per sample
    static constexpr int kHeaderH = 26;

    struct DragItem
    {
        upic::EnvPoint p;
        bool sel = false;
        bool pinFirst = false;
        bool pinLast = false;
    };

    std::vector<upic::Envelope>* envs = nullptr;
    int* selected = nullptr;
    std::function<void()> onChange;
    // v1.33.4 (L15, part 2): the undo transaction
    std::function<bool()> onEditStart;
    std::function<void()> onEditEnd;
    juce::CriticalSection* modelLock = nullptr;
    juce::CriticalSection dummyLock;
    std::vector<int> selIdxs;  // the selected point indices
    float candX = -1.0f;       // the tap-to-place spot for +
    std::vector<DragItem> dragBase;
    juce::Point<float> dragStartPos;
    juce::TextButton addBtn{ "+" }, delBtn{ "-" };
    std::function<void()> onOpenTools;   // D17: the owner's tools card
    juce::TextButton envToolsBtn;        // D17: the compact opener

    void clearSelection() { selIdxs.clear(); }
    bool isSelected(int i) const
    {
        return std::find(selIdxs.begin(), selIdxs.end(), i) != selIdxs.end();
    }
    void beginDrag(upic::Envelope* env, juce::Point<float> pos)
    {
        dragStartPos = pos;
        dragBase.clear();
        dragBase.reserve(env->points.size());
        for (size_t i = 0; i < env->points.size(); ++i)
        {
            DragItem item;
            item.p = env->points[i];
            item.sel = isSelected((int) i);
            item.pinFirst = item.p.x <= 1.0e-4f;
            item.pinLast  = item.p.x >= 1.0f - 1.0e-4f;
            dragBase.push_back(item);
        }
    }
    void updateButtons()
    {
        const int n = pointCount();
        // a preset applied elsewhere may have shrunk the curve under us
        selIdxs.erase(std::remove_if(selIdxs.begin(), selIdxs.end(),
                                     [n](int i){ return i < 0 || i >= n; }),
                      selIdxs.end());
        addBtn.setEnabled(n > 0 && n < kMaxPoints);
        delBtn.setEnabled(n > 2 && ! selIdxs.empty());
    }

    upic::Envelope* current()
    {
        if (!envs || !selected || envs->empty()) return nullptr;
        for (auto& x : *envs) if (x.id == *selected) return &x;
        return &envs->front();
    }
    const upic::Envelope* current() const
    {
        if (!envs || !selected || envs->empty()) return nullptr;
        for (auto& x : *envs) if (x.id == *selected) return &x;
        return &envs->front();
    }
    juce::Rectangle<float> plotRect() const
    { auto r = getLocalBounds().toFloat().reduced(6); r.removeFromTop(kHeaderH); return r; }
    static upic::curve_plot::Plot curvePlot (const juce::Rectangle<float>& r)
    { return { r.getX(), r.getY(), r.getWidth(), r.getHeight() }; }
    juce::Point<float> toPixel(upic::EnvPoint p, juce::Rectangle<float> plot) const
    {
        const auto r = curvePlot (plot);
        return { upic::curve_plot::xFor (r, p.x), upic::curve_plot::yFor (r, p.y) };
    }
    int nearest(juce::Point<float> pos, juce::Rectangle<float> plot, float maxD = 12.0f) const
    {
        auto* env = current(); if (!env) return -1;
        int best = -1; float bd = maxD;
        for (size_t i = 0; i < env->points.size(); ++i)
        {
            float d = toPixel(env->points[i], plot).getDistanceFrom(pos);
            if (d < bd) { bd = d; best = (int)i; }
        }
        return best;
    }
    static void sortPts(upic::Envelope* env)
    { std::sort(env->points.begin(), env->points.end(), [](auto& a, auto& b){ return a.x < b.x; }); }
    void notify() { repaint(); if (onChange) onChange(); }
};
