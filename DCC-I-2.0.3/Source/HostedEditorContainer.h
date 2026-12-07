#pragma once

#include <JuceHeader.h>
#include "PluginHost.h"
#include "UiPreferences.h"
#include "PreSpacePanel.h"
#include "AutomationAssignmentsUI.h"

class HostedEditorContainer final : public juce::Component,
                                    private juce::ChangeListener,
                                    private juce::AsyncUpdater,
                                    private PluginHost::EditorLifecycleListener
{
public:
    HostedEditorContainer (PluginHost&, std::uint64_t channelId);
    ~HostedEditorContainer() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool isHorizontal() const noexcept { return host.getChainLayout() < 0 ? preferences->horizontal() : host.getChainLayout() == 1; }
    void jumpToPlugin (std::uint64_t id);
    void refreshMeters() { updateCpuVisibility(); if (preSpacePanel.isShowing()) preSpacePanel.refreshMeter(); }

private:
    class EffectView;
    class ScrollRail final : public juce::Component
    {
    public:
        explicit ScrollRail (HostedEditorContainer& target) : owner (target) {}
        void paint (juce::Graphics&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        void mouseDown (const juce::MouseEvent&) override;
    private:
        HostedEditorContainer& owner;
    };
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void hostedPluginWillChange (std::uint64_t id) override;
    void hostedEditorsTakenByAnotherWindow() override;
    void clearEditors();
    void rebuildEditors();
    void requestRemoval (std::uint64_t id);
    void requestMove (std::uint64_t id, int direction);
    void showPluginSettingsMenu (std::uint64_t id, juce::Component& anchor);
    void showAutomation();
    void requestRenamePlugin (std::uint64_t);
    void requestCopyPluginSettings (std::uint64_t id);
    void requestPastePluginSettings (std::uint64_t id, const juce::ValueTree&);
    void scrollByWheel (const juce::MouseWheelDetails&, bool crossAxis = false);
    void updateClipboardButtons();
    void refreshAppearance();
    void updateCpuVisibility();
    void beginEffectDrag (std::uint64_t, const juce::MouseEvent&);
    void continueEffectDrag (const juce::MouseEvent&);
    void finishEffectDrag();
    void cancelEffectDrag();
    void updateDragTarget (juce::Point<int> screenPosition);
    void handleAsyncUpdate() override { resized(); }

    PluginHost& host;
    juce::SharedResourcePointer<DCCIUiPreferences> preferences;
    const std::uint64_t channelId;
    juce::Label title, copyStatus;
    juce::TextButton copyEffects { "Copy" }, pasteEffects { "Paste replace" };
    juce::TextButton takeEditors { "Show effects here" };
    juce::ComboBox jumpSelector, localLayout;
    juce::TextButton preSpaceToggle { "Pre-Space FX" };
    juce::TextButton automationButton { "Automation" }, foldMenu { "Fold" };
    std::unique_ptr<DCCIAutomationUI::Window> automationWindow;
    PreSpacePanel preSpacePanel;
    juce::Viewport viewport;
    ScrollRail scrollRail { *this };
    class Canvas final : public juce::Component
    { public: void paint (juce::Graphics&) override; } editorCanvas;
    class DropMarker final : public juce::Component
    { public: void paint (juce::Graphics&) override; } dropMarker;
    std::vector<std::unique_ptr<EffectView>> views;
    double wheelPixelRemainder = 0.0;
    bool hasEditorFocus = false;
    bool cpuWatching = false;
    bool layoutHorizontal = false, draggedFar = false;
    std::uint64_t draggingEffect = 0;
    std::uint64_t pendingJump = 0;
    int dropIndex = -1;
    juce::Point<int> dragScreenPosition;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HostedEditorContainer)
};
