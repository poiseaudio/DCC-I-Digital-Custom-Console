#pragma once

#include <JuceHeader.h>
#include <cstdint>
#include <limits>
#include "UiPreferences.h"

class PluginHost;

class PluginBrowser final : public juce::Component,
                            private juce::ListBoxModel,
                            private juce::Timer,
                            private juce::ChangeListener
{
public:
    explicit PluginBrowser (PluginHost&);
    ~PluginBrowser() override;
    void setHost (PluginHost&);

    void paint (juce::Graphics&) override;
    void resized() override;
    void setCanLoad (bool ready) { canLoad = ready; selectedRowsChanged (listBox.getSelectedRow()); }
    void refreshCatalogue() { displayedRegistryRevision = std::numeric_limits<std::uint64_t>::max(); changeListenerCallback (nullptr); }

private:
    int getNumRows() override;
    void paintListBoxItem (int rowNumber, juce::Graphics&, int width, int height, bool rowSelected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void selectedRowsChanged (int) override;

    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    void refreshFilters();
    void refreshLanguage();
    void rebuildManufacturerMenu();
    void rebuildCategoryMenu();
    void showSettings();
    void updateScanControls();
    void loadSelected();

    PluginHost* host;
    std::uint64_t hostGeneration = 0;
    int displayedLanguage = -1;
    juce::SharedResourcePointer<DCCIUiPreferences> preferences;
    juce::StringArray categoryNames;

    juce::Label heading;
    juce::TextEditor search;
    juce::ComboBox manufacturer, category;
    juce::TextButton settingsButton { "Settings" };
    juce::TextButton scanButton { "Scan" };
    juce::TextButton retryButton { "Rescan" };
    juce::TextButton loadButton { "Load" };
    double progressValue = 0.0;
    juce::ProgressBar progressBar;
    bool loadingPlugin = false;
    bool canLoad = true;
    juce::Label status;
    juce::ListBox listBox;

    juce::Array<juce::PluginDescription> allPlugins;
    juce::Array<juce::StringArray> allCategories;
    juce::Array<juce::PluginDescription> filteredPlugins;
    std::uint64_t displayedRegistryRevision = std::numeric_limits<std::uint64_t>::max();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginBrowser)
};
