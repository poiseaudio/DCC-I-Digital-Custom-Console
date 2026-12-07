#include "HostedEditorContainer.h"
#include "ChannelRegistry.h"
#include "ShutdownTrace.h"
#include "ConsoleWidgets.h"
#include "CpuMeterBar.h"
#include "LinkControlsUI.h"
#include <algorithm>
using DCCILocalisation::text;

namespace
{
class RenamePrompt final : public juce::AlertWindow
{
public:
    RenamePrompt() : juce::AlertWindow (DCCILocalisation::text ("Rename plugin"), DCCILocalisation::text ("Leave the name empty to restore the original plugin name."), juce::MessageBoxIconType::NoIcon)
    { setLookAndFeel (&look); }
    ~RenamePrompt() override { setLookAndFeel (nullptr); }
private:
    DCCILookAndFeel look;
};
}


namespace
{
class PluginNameLabel final : public juce::Label
{
public:
    void setVertical (bool next)
    {
        if (vertical == next) return;
        vertical = next; getProperties().set ("DCCIVerticalHeader", next); repaint();
    }
    void paint (juce::Graphics& g) override
    {
        if (! vertical) { juce::Label::paint (g); return; }
        // Rotate only the drawing, keeping hit-testing and drag coordinates
        // in the narrow strip's ordinary bounds.
        juce::Graphics::ScopedSaveState save (g);
        g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi)
                            .translated (0, static_cast<float> (getHeight())));
        g.setColour (findColour (juce::Label::textColourId));
        g.setFont (getLookAndFeel().getLabelFont (*this));
        g.drawFittedText (getText(), juce::Rectangle<int> (0, 0, getHeight(), getWidth()).reduced (4, 0),
                          juce::Justification::centred, 1, .85f);
    }
private:
    bool vertical = false;
};

class PluginFoldButton final : public juce::TextButton
{
public:
    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        getLookAndFeel().drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId), hover, down);
        const auto c = getLocalBounds().toFloat().getCentre(); juce::Path path;
        if (getToggleState()) { path.startNewSubPath (c.x - 2, c.y - 4); path.lineTo (c.x + 2, c.y); path.lineTo (c.x - 2, c.y + 4); }
        else { path.startNewSubPath (c.x - 4, c.y - 2); path.lineTo (c.x, c.y + 2); path.lineTo (c.x + 4, c.y - 2); }
        g.setColour (ConsoleTheme::text()); g.strokePath (path, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
};
}

class HostedEditorContainer::EffectView final : public juce::Component, private juce::Timer
{
public:
    EffectView (HostedEditorContainer& container, PluginHost& h, int effectIndex)
        : owner (container), host (h), index (effectIndex), id (h.getPluginId (effectIndex)),
          editor (h.createHostedEditor (effectIndex))
    {
        setOpaque (true);
        cpuBar.setComponentID ("pluginCpu-" + juce::String (id)); addAndMakeVisible (cpuBar);
        fold.setComponentID ("effectFold-" + juce::String (id));
        fold.onClick = [this] { host.setPluginFolded (id, ! host.isPluginFolded (id)); };
        addAndMakeVisible (fold);
        updateIndex (index);
        name.setFont (ConsoleTheme::font (15.0f).withStyle ("Bold"));
        ConsoleTheme::labelStyle (name);
        addAndMakeVisible (name);
        name.setComponentID ("effectDragHandle-" + juce::String (id));
        name.getProperties().set ("DCCIKeepText", true);
        name.getProperties().set ("DCCIKeepTooltip", true);
        name.setTooltip ("Drag the header to reorder this effect. Hold while scrolling; release to drop.");
        name.setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        name.setViewportIgnoreDragFlag (true); name.addMouseListener (this, false);

        bypass.setComponentID ("effectBypass");
        updateBypass();
        bypass.onClick = [this]
        {
            const bool shouldBypass = ! host.isPluginBypassedById (id);
            host.setPluginBypassedById (id, shouldBypass);
            updateBypass();
        };
        addAndMakeVisible (bypass);

        remove.onClick = [&container, effectId = id] { container.requestRemoval (effectId); };
        addAndMakeVisible (remove);

        moveUp.setTooltip ("Move this effect earlier in the chain");
        moveDown.setTooltip ("Move this effect later in the chain");
        moveUp.onClick = [&container, effectId = id] { container.requestMove (effectId, -1); };
        moveDown.onClick = [&container, effectId = id] { container.requestMove (effectId, 1); };
        addAndMakeVisible (moveUp);
        addAndMakeVisible (moveDown);

        settings.setComponentID ("effectSettings-" + juce::String (id));
        settings.setTooltip ("Plugin options: rename, assign automation, copy or paste settings.");
        settings.onClick = [this] { owner.showPluginSettingsMenu (id, settings); };
        addAndMakeVisible (settings);

        controlsCaption.setText ("Link Controls", juce::dontSendNotification);
        addAndMakeVisible (controlsCaption);
        keyboardTarget.setComponentID ("controlKeys-" + juce::String (id));
        keyboardTarget.setTooltip ("Use keyboard 1-4 for this effect. Only one effect can be armed at a time. Text entry is excluded.");
        keyboardTarget.onClick = [this] { DCCIControlKeys::arm (host, id); refreshLinks(); keyboardTarget.grabKeyboardFocus(); };
        addAndMakeVisible (keyboardTarget);
        for (int i = 0; i < 4; ++i)
        {
            auto& button = controlButtons[static_cast<std::size_t> (i)]; button.setButtonText (juce::String (i + 1));
            button.setComponentID ("controlLink-" + juce::String (id) + "-" + juce::String (i + 1));
            button.activate = [this, i]
            {
                const auto link = host.getControlLink (id, i);
                if (link.lead.empty() || link.follow.empty()) DCCIControlKeys::showEditor (host, id, i);
                else { juce::String error; host.toggleControlLink (id, i, error); }
                refreshLinks();
            };
            button.edit = [this, i] { DCCIControlKeys::showEditor (host, id, i); };
            button.clear = [this, i] { juce::String error; host.setControlLink (id, i, {}, error); refreshLinks(); };
            button.setTooltip ("Click to enable or disable. Double-click to assign controls. Right-click to clear.");
            addAndMakeVisible (button);
        }
        refreshLinks();
        if (editor != nullptr)
        {
            editor->getProperties().set ("DCCINativeText", true);
            addAndMakeVisible (*editor);
            if (dynamic_cast<juce::GenericAudioProcessorEditor*> (editor.get()) != nullptr)
                editor->addMouseListener (&owner, true);
        }
        else
        {
            noEditor.setText ("This effect has no native editor", juce::dontSendNotification);
            ConsoleTheme::labelStyle (noEditor, true);
            addAndMakeVisible (noEditor);
        }
        warning.setFont (ConsoleTheme::font (10.5f));
        warning.setColour (juce::Label::textColourId, ConsoleTheme::yellow());
        warning.setComponentID ("effectLayoutWarning");
        addAndMakeVisible (warning); refreshWarning(); refreshFoldState(); startTimerHz (5);
    }

    ~EffectView() override
    {
        stopTimer();
        if (editor != nullptr)
        {
            editor->removeMouseListener (&owner);
            removeChildComponent (editor.get());
            DCCITrace::Scope editorTrace (editor->getAudioProcessor(), "close editor", diagnosticName);
            editor->getAudioProcessor()->editorBeingDeleted (editor.get());
            editor.reset();
        }
    }

    std::uint64_t getEffectId() const noexcept { return id; }

    void childBoundsChanged (juce::Component* child) override
    {
        if (child == editor.get())
            owner.triggerAsyncUpdate(); // Coalesce native AU/VST3 size requests; never recreate its editor.
    }

    void retireEditor()
    {
        if (editor != nullptr)
        {
            editor->removeMouseListener (&owner);
            host.retireHostedEditor (id, std::move (editor));
        }
    }

    void updateIndex (int newIndex)
    {
        index = newIndex;
        updateBypass();
        diagnosticName = host.getPluginName (index);
        name.setText (juce::String (index + 1) + "  " + diagnosticName,
                      juce::dontSendNotification);
        moveUp.setEnabled (index > 0);
        moveDown.setEnabled (index + 1 < host.getNumPlugins());
        refreshWarning();
        refreshAppearance();
    }

    void refreshAppearance()
    {
        moveUp.setComponentID (owner.isHorizontal() ? "effectLeft" : "effectUp");
        moveDown.setComponentID (owner.isHorizontal() ? "effectRight" : "effectDown");
        settings.setComponentID ("effectSettings-" + juce::String (id));
        DCCILocalisation::bindStaticText (*this);
        settings.setTitle (text ("Plugin settings"));
        refreshFoldState(); updateBypass(); refreshLinks(); repaint();
    }
    void mouseDown (const juce::MouseEvent& event) override
    {
        if (event.mods.isLeftButtonDown() && (event.originalComponent == &name
            || (event.originalComponent == this && (isVerticalFolded() || (event.position.y >= 22 && event.position.y < 72))))) owner.beginEffectDrag (id, event);
    }
    void mouseDrag (const juce::MouseEvent& event) override { owner.continueEffectDrag (event); }
    void mouseUp (const juce::MouseEvent&) override { owner.finishEffectDrag(); }

    int preferredHeight() const
    {
        if (folded)
        {
            if (! owner.isHorizontal()) return 78;
            // A collapsed strip fits the pane, even if its hidden native editor
            // is much taller. Reserve both the scrollbar and the canvas gutters.
            return juce::jmax (120, owner.viewport.getHeight() - owner.viewport.getScrollBarThickness() - 16);
        }
        return 112 + warningHeight() + (editor != nullptr ? juce::jmax (260, editor->getHeight()) : 50) + 18;
    }

    int preferredWidth() const
    {
        if (isVerticalFolded()) return 56;
        return editor != nullptr ? juce::jmax (620, editor->getWidth() + 32) : 620;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (ConsoleTheme::panel());
        g.setColour (ConsoleTheme::panel());
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 8.0f);
        g.setColour (ConsoleTheme::border());
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 8.0f, 1.0f);
        if (owner.draggingEffect == id)
        { g.setColour (ConsoleTheme::accent()); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 8.0f, 2.0f); }
    }

    void resized() override
    {
        if (isVerticalFolded())
        {
            fold.setBounds ((getWidth() - 28) / 2, 9, 28, 30);
            cpuBar.setBounds (6, 51, 8, juce::jmax (1, getHeight() - 68));
            name.setBounds (18, 49, getWidth() - 26, juce::jmax (1, getHeight() - 65));
            return; // Hidden native editors retain their full original size.
        }
        auto header = getLocalBounds().withTrimmedTop (22).removeFromTop (50).reduced (12, 6);
        fold.setBounds (header.removeFromLeft (28)); header.removeFromLeft (6);
        remove.setBounds (header.removeFromRight (90));
        header.removeFromRight (8);
        bypass.setBounds (header.removeFromRight (94));
        header.removeFromRight (8);
        moveDown.setBounds (header.removeFromRight (32));
        header.removeFromRight (5);
        moveUp.setBounds (header.removeFromRight (32));
        header.removeFromRight (8);
        settings.setBounds (header.removeFromRight (32));
        header.removeFromRight (8);
        name.setBounds (header);

        cpuBar.setBounds (16, 5, getWidth() - 32, 16);
        auto links = juce::Rectangle<int> (16, 73, getWidth() - 32, 26);
        controlsCaption.setBounds (links.removeFromLeft (130));
        for (auto& button : controlButtons) { button.setBounds (links.removeFromLeft (30)); links.removeFromLeft (6); }
        keyboardTarget.setBounds (links.removeFromLeft (36));
        warning.setBounds (16, 104, getWidth() - 32, warningHeight());
        if (editor != nullptr)
            editor->setTopLeftPosition (16, 112 + warningHeight());
        else
            noEditor.setBounds (16, 112 + warningHeight(), getWidth() - 32, 34);
    }

    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        // Generic JUCE backgrounds are handled by the recursive listener;
        // avoid a second scroll when their default handler bubbles here.
        if (event.originalComponent == &name || event.originalComponent == this)
        { owner.scrollByWheel (wheel, owner.isHorizontal() && event.mods.isShiftDown()); return; }
        if (editor && dynamic_cast<juce::GenericAudioProcessorEditor*> (editor.get())
            && (event.originalComponent == editor.get() || editor->isParentOf (event.originalComponent))) return;
        juce::Component::mouseWheelMove (event, wheel);
    }

private:
    HostedEditorContainer& owner;
    PluginHost& host;
    int index;
    const std::uint64_t id;
    bool folded = false;
    PluginFoldButton fold;
    DCCICpuBar cpuBar;
    PluginNameLabel name;
    juce::Label noEditor, warning;
    juce::TextButton bypass { "Bypass" }, remove { "Remove" };
    juce::TextButton moveUp { "" }, moveDown { "" };
    juce::TextButton settings { "" };
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    juce::String diagnosticName;
    juce::Label controlsCaption;
    std::array<DCCIControlLinkButton, 4> controlButtons;
    juce::TextButton keyboardTarget { "K" };
    bool isVerticalFolded() const noexcept { return folded && owner.isHorizontal(); }
    void refreshFoldState()
    {
        folded = host.isPluginFolded (id); fold.setToggleState (folded, juce::dontSendNotification);
        const bool narrow = isVerticalFolded();
        name.setVertical (narrow); cpuBar.setVertical (narrow);
        name.setTooltip (diagnosticName + "\n" + text ("Drag the header to reorder this effect. Hold while scrolling; release to drop."));
        for (auto* action : { &bypass, &remove, &moveUp, &moveDown, &settings }) action->setVisible (! narrow);
        fold.setTooltip (text (folded ? "Unfold plugin" : "Fold plugin"));
        if (editor) editor->setVisible (! folded);
        noEditor.setVisible (! folded && ! editor); warning.setVisible (! folded);
        controlsCaption.setVisible (! folded); keyboardTarget.setVisible (! folded);
        for (auto& button : controlButtons) button.setVisible (! folded);
    }
    void refreshLinks()
    {
        for (int i = 0; i < 4; ++i)
            controlButtons[static_cast<std::size_t> (i)].setToggleState (host.getControlLink (id, i).enabled, juce::dontSendNotification);
        keyboardTarget.setToggleState (DCCIControlKeys::armed (host, id), juce::dontSendNotification);
    }
    int warningHeight() const { return warning.getText().isEmpty() ? 0 : 22; }
    void updateBypass()
    {
        const bool active = host.isPluginBypassedById (id);
        bypass.setToggleState (active, juce::dontSendNotification);
        bypass.setButtonText (text (active ? "Bypassed" : "Bypass"));
        bypass.getProperties().set ("DCCIKeepText", true);
        warning.getProperties().set ("DCCIKeepText", true);
    }
    void refreshWarning()
    {
        const auto unavailable = host.getPluginPlaybackWarning (index);
        const auto message = text (unavailable.isNotEmpty() ? unavailable : host.getPluginProcessingDescription (index));
        warning.setColour (juce::Label::textColourId, unavailable.isNotEmpty() ? ConsoleTheme::warningText() : ConsoleTheme::secondary());
        if (warning.getText() == message) return;
        warning.setText (message, juce::dontSendNotification); owner.triggerAsyncUpdate();
    }
    void timerCallback() override
    {
        if (! isShowing() || ! getBounds().intersects (owner.viewport.getViewArea())) return;
        if (! folded) { refreshWarning(); refreshLinks(); }
        cpuBar.update (host.getPluginCpu (id));
    }
};

void HostedEditorContainer::Canvas::paint (juce::Graphics& g) { g.fillAll (ConsoleTheme::panel()); }
void HostedEditorContainer::DropMarker::paint (juce::Graphics& g) { g.fillAll (ConsoleTheme::accent()); }
void HostedEditorContainer::ScrollRail::paint (juce::Graphics& g)
{
    g.setColour (ConsoleTheme::surface()); g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), 6.0f);
    g.setColour (ConsoleTheme::secondary());
    juce::Path arrows;
    if (owner.isHorizontal())
    {
        const auto y = static_cast<float> (getHeight()) * .5f, right = static_cast<float> (getWidth()) - 12.0f;
        arrows.addTriangle (12, y, 20, y - 5, 20, y + 5);
        arrows.addTriangle (right, y, right - 8, y - 5, right - 8, y + 5);
    }
    else
    {
        const auto x = static_cast<float> (getWidth()) * .5f, bottom = static_cast<float> (getHeight()) - 12.0f;
        arrows.addTriangle (x, 12, x - 5, 20, x + 5, 20);
        arrows.addTriangle (x, bottom, x - 5, bottom - 8, x + 5, bottom - 8);
    }
    g.fillPath (arrows);
}

void HostedEditorContainer::ScrollRail::mouseWheelMove (const juce::MouseEvent&,
                                                         const juce::MouseWheelDetails& wheel)
{
    owner.scrollByWheel (wheel);
}

void HostedEditorContainer::ScrollRail::mouseDown (const juce::MouseEvent& event)
{
    auto& viewport = owner.viewport;
    const bool horizontal = owner.isHorizontal();
    const int direction = (horizontal ? event.getPosition().x < getWidth() / 2 : event.getPosition().y < getHeight() / 2) ? -1 : 1;
    if (horizontal) viewport.setViewPosition (viewport.getViewPositionX() + direction * juce::jmax (80, viewport.getWidth() / 2), viewport.getViewPositionY());
    else viewport.setViewPosition (viewport.getViewPositionX(), viewport.getViewPositionY() + direction * juce::jmax (80, viewport.getHeight() / 2));
}

HostedEditorContainer::HostedEditorContainer (PluginHost& h, std::uint64_t selectedChannelId)
    : host (h), channelId (selectedChannelId), preSpacePanel (h)
{
    setOpaque (true); editorCanvas.setOpaque (true);
    layoutHorizontal = isHorizontal(); preferences->addChangeListener (this);
    jumpSelector.setComponentID ("jumpToPlugin"); jumpSelector.setTextWhenNothingSelected (text ("Jump to"));
    jumpSelector.onChange = [this]
    {
        const int index = jumpSelector.getSelectedId() - 1;
        if (index >= 0 && index < host.getNumPlugins()) jumpToPlugin (host.getPluginId (index));
        jumpSelector.setSelectedId (0, juce::dontSendNotification);
    };
    foldMenu.setComponentID ("foldPluginWindows");
    foldMenu.onClick = [this]
    {
        juce::PopupMenu menu; menu.setLookAndFeel (&getLookAndFeel());
        menu.addItem (1, text ("Fold all"), host.getNumPlugins() > 0);
        menu.addItem (2, text ("Unfold all"), host.getNumPlugins() > 0);
        juce::Component::SafePointer<HostedEditorContainer> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&foldMenu), [safe] (int choice)
        { if (safe && (choice == 1 || choice == 2)) safe->host.setAllPluginsFolded (choice == 1); });
    };
    automationButton.setComponentID ("automationAssignments");
    automationButton.getProperties().set ("DCCIKeepText", true);
    automationButton.onClick = [this] { showAutomation(); };
    localLayout.setComponentID ("chainLayoutOverride");
    localLayout.onChange = [this] { host.setChainLayout (localLayout.getSelectedId() - 2); };
    preSpaceToggle.setComponentID ("preSpaceToggle");
    preSpaceToggle.setTooltip ("Preprocessing before reverb, delay and other spatial effects.");
    preSpaceToggle.onClick = [this]
    {
        auto s = host.getPreSpaceSettings(); s.open = ! s.open;
        host.setPreSpaceSettings (s); refreshAppearance();
        if (s.open) viewport.setViewPosition (0, 0);
    };
    // Complete a fine-panel expansion in the click's layout pass so its
    // controls never paint once inside the preceding, shorter card.
    preSpacePanel.sizeChanged = [this] { resized(); };
    for (auto* child : std::initializer_list<juce::Component*> { &jumpSelector, &localLayout, &preSpaceToggle, &automationButton, &foldMenu }) addAndMakeVisible (child);
    editorCanvas.addChildComponent (preSpacePanel);
    host.addChangeListener (this);
    host.addEditorLifecycleListener (this);
    ChannelRegistry::get().addChangeListener (this);

    title.getProperties().set ("DCCIKeepText", true); copyStatus.getProperties().set ("DCCIKeepText", true);
    title.setFont (ConsoleTheme::font (13.0f).withStyle ("Bold"));
    ConsoleTheme::labelStyle (title);
    addAndMakeVisible (title);
    copyStatus.setFont (ConsoleTheme::font (10.5f));
    ConsoleTheme::labelStyle (copyStatus, true);
    copyStatus.setText (text ("Copy includes settings and bypass. Paste replaces this channel's effects."),
                        juce::dontSendNotification);
    addAndMakeVisible (copyStatus);

    copyEffects.setTooltip ("Copy this channel's effect order, plugin settings and bypass states");
    copyEffects.onClick = [this]
    {
        const auto channel = ChannelRegistry::get().find (channelId);
        if (! channel || host.isBusy())
            return;
        auto snapshot = host.createState();
        ChannelRegistry::get().copyEffects (snapshot, channel->name);
        const int count = snapshot.getNumChildren();
        copyStatus.setText (DCCILocalisation::format (count == 1 ? "Copied {0} effect from {1}" : "Copied {0} effects from {1}", juce::String (count), channel->name), juce::dontSendNotification);
        updateClipboardButtons();
    };
    addAndMakeVisible (copyEffects);

    pasteEffects.setTooltip ("Replace this channel's effects with the copied chain and settings");
    pasteEffects.onClick = [this]
    {
        const auto copied = ChannelRegistry::get().copiedEffects();
        if (! copied || host.isBusy())
            return;
        copyStatus.setText (text ("Loading copied effects..."), juce::dontSendNotification);
        pasteEffects.setEnabled (false);
        const int count = copied->state.getNumChildren();
        juce::Component::SafePointer<HostedEditorContainer> safe (this);
        host.pasteEffectsAsync (copied->state,
            [safe, count] (bool ok, const juce::String& error)
            {
                if (safe == nullptr)
                    return;
                safe->copyStatus.setText (ok ? DCCILocalisation::format (count == 1 ? "Pasted {0} effect" : "Pasted {0} effects", juce::String (count)) : text (error),
                                          juce::dontSendNotification);
                safe->updateClipboardButtons();
            });
    };
    addAndMakeVisible (pasteEffects);

    takeEditors.onClick = [this]
    {
        host.claimEditorView (this);
        hasEditorFocus = true;
        takeEditors.setVisible (false);
        rebuildEditors();
    };
    addAndMakeVisible (takeEditors);
    takeEditors.setVisible (false);

    viewport.setViewedComponent (&editorCanvas, false);
    viewport.getProperties().set ("DCCIChainScrollTarget", true);
    viewport.getProperties().set ("DCCIChainHorizontal", isHorizontal());
    viewport.getProperties().set ("DCCIChainWheel", juce::var (juce::var::NativeFunction ([this] (const juce::var::NativeFunctionArgs& args) -> juce::var
    {
        if (args.numArguments < 2) return false;
        juce::MouseWheelDetails wheel; wheel.deltaX = static_cast<float> (args.arguments[0]); wheel.deltaY = static_cast<float> (args.arguments[1]);
        scrollByWheel (wheel, args.numArguments > 2 && static_cast<bool> (args.arguments[2])); return true;
    })));
    viewport.setScrollBarsShown (true, true);
    addAndMakeVisible (viewport);
    addAndMakeVisible (scrollRail);
    dropMarker.setInterceptsMouseClicks (false, false); editorCanvas.addChildComponent (dropMarker);

    host.claimEditorView (this);
    hasEditorFocus = true;
    rebuildEditors();
    refreshAppearance(); updateClipboardButtons();
    title.setVisible (false); copyStatus.setVisible (false); copyEffects.setVisible (false); pasteEffects.setVisible (false);
}

HostedEditorContainer::~HostedEditorContainer()
{
    if (cpuWatching) { host.addCpuMeterReader (false); cpuWatching = false; }
    cancelEffectDrag(); preferences->removeChangeListener (this);
    viewport.getProperties().remove ("DCCIChainWheel");
    cancelPendingUpdate();
    host.releaseEditorView (this);
    host.removeEditorLifecycleListener (this);
    host.removeChangeListener (this);
    ChannelRegistry::get().removeChangeListener (this);
    // Window deletion may run inside a DAW close callback while its own locks
    // are held. Detach now; retire native views on the next UI dispatch turn.
    for (auto& view : views)
        view->retireEditor();
    clearEditors();
    viewport.setViewedComponent (nullptr, false);
}

void HostedEditorContainer::paint (juce::Graphics& g)
{
    g.fillAll (ConsoleTheme::panel());
    if (views.empty() && hasEditorFocus && ! host.getPreSpaceSettings().open)
    {
        g.setColour (ConsoleTheme::text()); g.setFont (DCCILocalisation::readableFont (ConsoleTheme::font (17.0f), text ("NO PROCESSORS LOADED")));
        g.drawText (text ("NO PROCESSORS LOADED"), getLocalBounds(), juce::Justification::centred);
        g.setColour (ConsoleTheme::secondary()); g.setFont (DCCILocalisation::readableFont (ConsoleTheme::font (10.0f), text ("ADD PLUGINS TO BUILD THIS CHANNEL'S SIGNAL CHAIN")));
        g.drawText (text ("ADD PLUGINS TO BUILD THIS CHANNEL'S SIGNAL CHAIN"), getLocalBounds().translated (0, 31), juce::Justification::centred);
    }
}

void HostedEditorContainer::mouseWheelMove (const juce::MouseEvent& event,
                                            const juce::MouseWheelDetails& wheel)
{
    for (auto* component = event.originalComponent; component != nullptr && component != this; component = component->getParentComponent())
    {
        if ((dynamic_cast<juce::Slider*> (component)
            || dynamic_cast<juce::ComboBox*> (component) || dynamic_cast<juce::TextEditor*> (component)
            || dynamic_cast<juce::Button*> (component))) return;
        if (auto* editor = dynamic_cast<juce::AudioProcessorEditor*> (component))
            if (event.originalComponent
                && editor->getControlParameterIndex (*event.originalComponent) >= 0) return;
    }
    scrollByWheel (wheel, isHorizontal() && event.mods.isShiftDown());
}

void HostedEditorContainer::scrollByWheel (const juce::MouseWheelDetails& wheel, bool crossAxis)
{
    const bool horizontal = isHorizontal() != crossAxis;
    const auto limit = horizontal ? juce::jmax (0, editorCanvas.getWidth() - viewport.getViewWidth())
                                  : juce::jmax (0, editorCanvas.getHeight() - viewport.getViewHeight());
    if (limit == 0) { wheelPixelRemainder = 0.0; return; }
    // A normal mouse wheel traverses the selected axis. A trackpad retains
    // its dominant axis, and Shift-wheel can explore an oversized editor.
    const auto delta = horizontal && std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
    wheelPixelRemainder -= static_cast<double> (delta) * 240.0;
    const auto pixels = static_cast<int> (wheelPixelRemainder);
    wheelPixelRemainder -= pixels;
    const auto old = horizontal ? viewport.getViewPositionX() : viewport.getViewPositionY();
    const auto next = juce::jlimit (0, limit, old + pixels);
    if (horizontal) viewport.setViewPosition (next, viewport.getViewPositionY());
    else viewport.setViewPosition (viewport.getViewPositionX(), next);
    if (old == next) wheelPixelRemainder = 0.0;
    if (draggingEffect) updateDragTarget (dragScreenPosition);
}

void HostedEditorContainer::resized()
{
    auto area = getLocalBounds().reduced (8);
    auto tools = area.removeFromTop (32);
    preSpaceToggle.setBounds (tools.removeFromRight (145)); tools.removeFromRight (8);
    automationButton.setBounds (tools.removeFromRight (105)); tools.removeFromRight (8);
    foldMenu.setBounds (tools.removeFromRight (66)); tools.removeFromRight (8);
    localLayout.setBounds (tools.removeFromRight (175)); tools.removeFromRight (8);
    jumpSelector.setBounds (tools); area.removeFromTop (8);
    const bool preOpen = host.getPreSpaceSettings().open;
    preSpacePanel.setVisible (preOpen);
    const int preHeight = preSpacePanel.preferredHeight();
    if (takeEditors.isVisible()) takeEditors.setBounds (area.removeFromTop (30).removeFromRight (180));
    else takeEditors.setBounds (juce::Rectangle<int> {});
    scrollRail.setVisible (! views.empty() || preOpen); viewport.setVisible (! views.empty() || preOpen);
    if (! views.empty() || preOpen) scrollRail.setBounds (isHorizontal() ? area.removeFromBottom (24).reduced (2, 0)
                                                             : area.removeFromLeft (24).reduced (0, 2));
    viewport.setBounds (area);
    // Never stretch or rescale a native editor. Both axes remain scrollable
    // when a plugin is larger than the processing viewport.
    if (isHorizontal())
    {
        int x = 8, height = juce::jmax (1, viewport.getHeight() - viewport.getScrollBarThickness());
        if (preOpen) { preSpacePanel.setBounds (x, 8, 650, preHeight); x += 662; height = juce::jmax (height, preHeight + 16); }
        for (const auto& view : views) height = juce::jmax (height, view->preferredHeight() + 16);
        for (const auto& view : views)
        { view->setBounds (x, 8, view->preferredWidth(), view->preferredHeight()); x += view->getWidth() + 12; }
        editorCanvas.setSize (juce::jmax (viewport.getWidth() - viewport.getScrollBarThickness(), x), height);
    }
    else
    {
        const int rowWidth = juce::jmax (620, viewport.getWidth() - viewport.getScrollBarThickness() - 16);
        int width = rowWidth + 16, y = 8;
        if (preOpen) { preSpacePanel.setBounds (8, y, juce::jmax (650, rowWidth), preHeight); y += preHeight + 12; width = juce::jmax (width, 666); }
        for (const auto& view : views) width = juce::jmax (width, view->preferredWidth() + 16);
        for (const auto& view : views)
        { view->setBounds (8, y, juce::jmax (rowWidth, view->preferredWidth()), view->preferredHeight()); y += view->getHeight() + 12; }
        editorCanvas.setSize (views.empty() && ! preOpen ? juce::jmax (1, viewport.getWidth() - 16) : width,
                             juce::jmax (viewport.getHeight() - viewport.getScrollBarThickness(), y));
    }
    if (draggingEffect) updateDragTarget (dragScreenPosition);
}

void HostedEditorContainer::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &preferences.get()) { refreshAppearance(); return; }
    if (source == &host) refreshAppearance();
    if (source == &host && hasEditorFocus && ! host.isBusy() && draggingEffect == 0)
        rebuildEditors();
    updateClipboardButtons();
}

void HostedEditorContainer::updateClipboardButtons()
{
    const bool available = ! host.isBusy();
    editorCanvas.setEnabled (available);
    copyEffects.setEnabled (available);
    takeEditors.setEnabled (available);
    pasteEffects.setEnabled (available && ChannelRegistry::get().hasCopiedEffects());
}

void HostedEditorContainer::rebuildEditors()
{
    if (! hasEditorFocus || host.isBusy())
        return;
    const int count = host.getNumPlugins();
    jumpSelector.clear (juce::dontSendNotification);
    for (int i = 0; i < count; ++i) jumpSelector.addItem (juce::String (i + 1) + "  " + host.getPluginName (i), i + 1);
    std::vector<std::unique_ptr<EffectView>> ordered;
    ordered.reserve (static_cast<size_t> (count));
    for (int i = 0; i < count; ++i)
    {
        const auto wantedId = host.getPluginId (i);
        auto found = std::find_if (views.begin(), views.end(), [wantedId] (const auto& view)
        {
            return view != nullptr && view->getEffectId() == wantedId;
        });
        if (found != views.end())
            ordered.push_back (std::move (*found));
        else
        {
            auto view = std::make_unique<EffectView> (*this, host, i);
            editorCanvas.addAndMakeVisible (*view);
            ordered.push_back (std::move (view));
        }
    }
    for (auto& view : views)
        if (view != nullptr) editorCanvas.removeChildComponent (view.get());
    views = std::move (ordered);
    title.setText (count == 0 ? text ("Choose an effect and click Add")
                              : juce::String (count) + " EFFECT" + (count == 1 ? "" : "S") + " - TOP TO BOTTOM",
                   juce::dontSendNotification);
    for (int i = 0; i < static_cast<int> (views.size()); ++i)
        views[static_cast<size_t> (i)]->updateIndex (i);

    resized();
    if (pendingJump) jumpToPlugin (pendingJump);
    repaint();
}

void HostedEditorContainer::hostedEditorsTakenByAnotherWindow()
{
    cancelEffectDrag(); hasEditorFocus = false;
    clearEditors();
    title.setText (text ("Effects shown in another DCCI window"), juce::dontSendNotification);
    takeEditors.setVisible (true);
    resized();
}

void HostedEditorContainer::hostedPluginWillChange (std::uint64_t id)
{
    if (draggingEffect && (id == 0 || id == draggingEffect)) cancelEffectDrag();
    if (id == 0)
    {
        if (host.isShuttingDown())
            for (auto& view : views) view->retireEditor();
        clearEditors();
        return;
    }

    // Keep the other plugins' native editors alive. Recreating all of them
    // whenever one effect is removed can stall playback or crash some editors.
    for (auto it = views.begin(); it != views.end(); ++it)
        if ((*it)->getEffectId() == id)
        {
            editorCanvas.removeChildComponent (it->get());
            views.erase (it);
            break;
        }

    // The surviving views get their new positions in rebuildEditors().
}

void HostedEditorContainer::clearEditors()
{
    cancelEffectDrag();
    for (auto& view : views)
        editorCanvas.removeChildComponent (view.get());
    views.clear();
}

void HostedEditorContainer::requestRemoval (std::uint64_t id)
{
    juce::Component::SafePointer<HostedEditorContainer> safe (this);
    juce::MessageManager::callAsync ([safe, id]
    {
        if (safe != nullptr)
            safe->host.removePluginById (id);
    });
}

void HostedEditorContainer::requestMove (std::uint64_t id, int direction)
{
    juce::Component::SafePointer<HostedEditorContainer> safe (this);
    juce::MessageManager::callAsync ([safe, id, direction]
    {
        if (safe != nullptr)
            safe->host.movePluginById (id, direction);
    });
}

void HostedEditorContainer::showPluginSettingsMenu (std::uint64_t id, juce::Component& anchor)
{
    if (host.isBusy()) return;
    const auto copied = ChannelRegistry::get().copiedPluginSettings();
    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());
    menu.addItem (3, text ("Rename plugin..."));
    menu.addItem (4, text ("Assign automation..."));
    menu.addSeparator();
    menu.addItem (1, text ("Copy settings"));
    menu.addItem (2, text ("Paste settings"), copied.has_value() && host.canPastePluginSettings (id, copied->state));
    if (copied)
    {
        menu.addSeparator();
        menu.addSectionHeader (DCCILocalisation::format ("Copied: {0}", copied->sourceName));
        if (! host.canPastePluginSettings (id, copied->state))
            menu.addSectionHeader (text ("Paste requires the same plugin and format"));
    }
    juce::Component::SafePointer<HostedEditorContainer> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&anchor), [safe, id, copied, target = juce::Component::SafePointer<juce::Component> (&anchor)] (int choice)
    {
        if (safe == nullptr) return;
        if (choice == 3) safe->requestRenamePlugin (id);
        else if (choice == 4 && target) DCCIAutomationUI::assignParameter (safe->host, id, *target, [safe] { if (safe) safe->showAutomation(); });
        else if (choice == 1) safe->requestCopyPluginSettings (id);
        else if (choice == 2 && copied) safe->requestPastePluginSettings (id, copied->state);
    });
}

void HostedEditorContainer::requestCopyPluginSettings (std::uint64_t id)
{
    juce::Component::SafePointer<HostedEditorContainer> safe (this);
    juce::MessageManager::callAsync ([safe, id]
    {
        if (safe == nullptr) return;
        juce::String error;
        const auto settings = safe->host.copyPluginSettings (id, error);
        if (safe == nullptr) return;
        if (settings.isValid())
        {
            juce::PluginDescription description;
            if (auto xml = juce::parseXML (settings.getProperty ("pluginDescription").toString())) description.loadFromXml (*xml);
            ChannelRegistry::get().copyPluginSettings (settings, description.name);
        }
        else if (error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, text ("Plugin settings"), text (error));
    });
}

void HostedEditorContainer::requestPastePluginSettings (std::uint64_t id, const juce::ValueTree& settings)
{
    juce::Component::SafePointer<HostedEditorContainer> safe (this);
    juce::MessageManager::callAsync ([safe, id, settings]
    {
        if (safe == nullptr) return;
        safe->host.pastePluginSettingsAsync (id, settings, [safe] (bool ok, const juce::String& error)
        {
            if (safe == nullptr) return;
            if (! ok && error.isNotEmpty())
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, text ("Plugin settings"), text (error));
            safe->updateClipboardButtons();
        });
    });
}

void HostedEditorContainer::refreshAppearance()
{
    preSpacePanel.refresh();
    preSpaceToggle.setToggleState (host.getPreSpaceSettings().open, juce::dontSendNotification);
    localLayout.clear (juce::dontSendNotification);
    localLayout.addItem (text ("Follow global layout"), 1); localLayout.addItem (text ("Vertical"), 2); localLayout.addItem (text ("Horizontal"), 3);
    localLayout.setSelectedId (host.getChainLayout() + 2, juce::dontSendNotification);
    automationButton.setButtonText (text ("Automation"));
    jumpSelector.setTextWhenNothingSelected (text ("Jump to"));
    const bool changed = layoutHorizontal != isHorizontal();
    layoutHorizontal = isHorizontal();
    viewport.getProperties().set ("DCCIChainHorizontal", layoutHorizontal);
    for (const auto& view : views) view->refreshAppearance();
    DCCILocalisation::bindStaticText (*this);
    wheelPixelRemainder = 0.0;
    if (changed) viewport.setViewPosition (0, 0);
    // A layout change during a drag keeps its capture and stable effect ID.
    resized(); repaint();
}
void HostedEditorContainer::beginEffectDrag (std::uint64_t id, const juce::MouseEvent& event)
{
    if (host.isBusy()) return;
    draggingEffect = id; draggedFar = false; dropIndex = -1;
    dragScreenPosition = event.getScreenPosition();
    juce::Component::beginDragAutoRepeat (30); repaint();
}
void HostedEditorContainer::continueEffectDrag (const juce::MouseEvent& event)
{
    if (! draggingEffect) return;
    dragScreenPosition = event.getScreenPosition();
    draggedFar = draggedFar || event.getDistanceFromDragStart() >= 4;
    if (! draggedFar) return;
    const auto point = viewport.getLocalPoint (nullptr, dragScreenPosition);
    // Timer-backed JUCE drag repeats keep edge scrolling active even when
    // the pointer stops moving. Scrolling never ends the mouse gesture.
    viewport.autoScroll (point.x, point.y, 42, 20);
    updateDragTarget (dragScreenPosition);
}
void HostedEditorContainer::updateDragTarget (juce::Point<int> position)
{
    if (! draggingEffect || ! draggedFar || views.empty()) return;
    const auto point = editorCanvas.getLocalPoint (nullptr, position);
    const auto coordinate = isHorizontal() ? point.x : point.y;
    dropIndex = 0;
    for (const auto& view : views)
    {
        if (view->getEffectId() == draggingEffect) continue;
        const auto middle = isHorizontal() ? view->getBounds().getCentreX() : view->getBounds().getCentreY();
        if (coordinate >= middle) ++dropIndex;
    }
    std::vector<EffectView*> others;
    for (const auto& view : views) if (view->getEffectId() != draggingEffect) others.push_back (view.get());
    int edge = 8;
    if (! others.empty())
        edge = dropIndex < static_cast<int> (others.size())
             ? (isHorizontal() ? others[static_cast<std::size_t> (dropIndex)]->getX() : others[static_cast<std::size_t> (dropIndex)]->getY()) - 6
             : (isHorizontal() ? others.back()->getRight() : others.back()->getBottom()) + 6;
    dropMarker.setBounds (isHorizontal() ? juce::Rectangle<int> (edge, 4, 3, editorCanvas.getHeight() - 8)
                                         : juce::Rectangle<int> (4, edge, editorCanvas.getWidth() - 8, 3));
    dropMarker.setVisible (true); dropMarker.toFront (false);
}
void HostedEditorContainer::cancelEffectDrag()
{
    draggingEffect = 0; dropIndex = -1; draggedFar = false;
    dropMarker.setVisible (false); repaint();
}
void HostedEditorContainer::finishEffectDrag()
{
    const auto id = draggingEffect; const auto index = dropIndex;
    const bool move = draggedFar && id != 0 && index >= 0;
    cancelEffectDrag();
    if (move && ! host.isBusy()) host.movePluginToIndexById (id, index);
    if (hasEditorFocus && ! host.isBusy()) rebuildEditors();
}

void HostedEditorContainer::jumpToPlugin (std::uint64_t id)
{
    pendingJump = id;
    if (host.isBusy()) return;
    if (! hasEditorFocus) { host.claimEditorView (this); hasEditorFocus = true; rebuildEditors(); }
    for (const auto& view : views)
        if (view->getEffectId() == id)
        {
            pendingJump = 0;
            viewport.setViewPosition (isHorizontal() ? juce::jmax (0, view->getX() - 8) : viewport.getViewPositionX(),
                                      juce::jmax (0, view->getY() - 8));
            view->repaint(); return;
        }
    pendingJump = 0;
}

void HostedEditorContainer::showAutomation()
{
    if (! automationWindow) automationWindow = std::make_unique<DCCIAutomationUI::Window> (host, *this);
    automationWindow->present();
}
void HostedEditorContainer::requestRenamePlugin (std::uint64_t id)
{
    auto* prompt = new RenamePrompt();
    prompt->addTextEditor ("name", host.getPluginAlias (id), text ("Name"));
    prompt->getTextEditor ("name")->setFont (ConsoleTheme::font (14));
    prompt->addButton (text ("OK"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    prompt->addButton (text ("Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<HostedEditorContainer> safe (this);
    prompt->enterModalState (true, juce::ModalCallbackFunction::create ([safe, prompt, id] (int result)
    { if (safe && result == 1) safe->host.renamePlugin (id, prompt->getTextEditorContents ("name")); }), true);
}

void HostedEditorContainer::updateCpuVisibility()
{
    const bool wanted = isShowing();
    if (wanted != cpuWatching) { host.addCpuMeterReader (wanted); cpuWatching = wanted; }
}

void HostedEditorContainer::visibilityChanged() { updateCpuVisibility(); }
void HostedEditorContainer::parentHierarchyChanged() { updateCpuVisibility(); }
