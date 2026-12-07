#include "PluginBrowser.h"
#include "PluginHost.h"
#include "PluginCategories.h"
#include "ConsoleWidgets.h"
#include "Localisation.h"
using DCCILocalisation::text;
using DCCILocalisation::format;

namespace
{
   #if JUCE_WINDOWS
    constexpr auto discoverableFormats = "VST3 effects";
   #else
    constexpr auto discoverableFormats = "VST3/AU effects";
   #endif
}

PluginBrowser::PluginBrowser (PluginHost& h)
    : host (&h),
      progressBar (progressValue),
      listBox ("Plugins", this)
{
    host->addChangeListener (this); preferences->addChangeListener (this);
    status.getProperties().set ("DCCIKeepText", true);

    heading.setText ("PLUGIN BROWSER", juce::dontSendNotification);
    heading.setFont (ConsoleTheme::font (12.0f).withStyle ("Bold"));
    ConsoleTheme::labelStyle (heading, true);
    addAndMakeVisible (heading);
    settingsButton.setComponentID ("pluginSettings");
    settingsButton.onClick = [this] { showSettings(); };
    addAndMakeVisible (settingsButton);
    settingsButton.setVisible (false);
    heading.setVisible (false);

    search.setTextToShowWhenEmpty ("Search plugins...", ConsoleTheme::secondary());
    search.onTextChange = [this] { refreshFilters(); };
    addAndMakeVisible (search);

    manufacturer.onChange = [this] { refreshFilters(); };
    addAndMakeVisible (manufacturer);
    manufacturer.setComponentID ("manufacturerFilter");
    category.setComponentID ("categoryFilter");
    category.onChange = [this] { refreshFilters(); };
    category.setTooltip ("Categories reported by the plugin; other formats of the same effect share its category");
    addAndMakeVisible (category);

    scanButton.onClick = [this]
    {
        if (host->isScanning())
            host->stopScan();
        else
            host->startScan();
        updateScanControls();
        startTimerHz (12);
    };
    scanButton.setButtonText ("Scan");
    scanButton.setComponentID ("scanPlugins");
    addAndMakeVisible (scanButton);

    retryButton.onClick = [this]
    {
        host->startScan (true);
        updateScanControls();
        startTimerHz (12);
    };
    retryButton.setTooltip ("Rescan all plugins, including cached and previously failed entries");
    addAndMakeVisible (retryButton);

    loadButton.onClick = [this] { loadSelected(); };
    loadButton.setEnabled (false);
    addAndMakeVisible (loadButton);

    progressBar.setPercentageDisplay (false);
    addAndMakeVisible (progressBar);

    status.setText (format ("Scan to discover {0}", text (discoverableFormats)),
                    juce::dontSendNotification);
    status.setFont (ConsoleTheme::font (11.5f));
    ConsoleTheme::labelStyle (status, true);
    status.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (status);

    listBox.setRowHeight (48);
    listBox.setOutlineThickness (0);
    addAndMakeVisible (listBox);

    manufacturer.addItem (text ("All manufacturers"), 1);
    manufacturer.setSelectedId (1, juce::dontSendNotification);
    category.addItem (text ("All categories"), 1);
    category.setSelectedId (1, juce::dontSendNotification);

    refreshLanguage(); changeListenerCallback (host);
}

PluginBrowser::~PluginBrowser()
{
    stopTimer();
    host->removeChangeListener (this); preferences->removeChangeListener (this);
}

void PluginBrowser::setHost (PluginHost& next)
{
    if (host == &next) return;
    // Changing tracks keeps the browser, search and filters. Compare installed
    // catalogue metadata once; sorting/categorisation is only needed if it
    // actually changed. No native plugin state getter is involved.
    const auto previous = host->getKnownPluginList().getTypes();
    const auto incoming = next.getKnownPluginList().getTypes();
    const bool same = previous.size() == incoming.size()
        && std::equal (previous.begin(), previous.end(), incoming.begin(), [] (const auto& a, const auto& b)
        {
            return a.isDuplicateOf (b) && a.name == b.name && a.manufacturerName == b.manufacturerName
                && a.category == b.category && a.pluginFormatName == b.pluginFormatName && a.version == b.version
                && a.isInstrument == b.isInstrument && a.numInputChannels == b.numInputChannels && a.numOutputChannels == b.numOutputChannels;
        });
    stopTimer(); host->removeChangeListener (this); ++hostGeneration;
    host = &next; host->addChangeListener (this); loadingPlugin = false;
    displayedRegistryRevision = same ? host->getRegistryRevision() : std::numeric_limits<std::uint64_t>::max();
    changeListenerCallback (host);
    if (same && ! host->isScanning())
        status.setText (format ("{0} effects - {1} skipped", juce::String (allPlugins.size()),
            juce::String (host->getKnownPluginList().getBlacklistedFiles().size())), juce::dontSendNotification);
}

void PluginBrowser::paint (juce::Graphics& g)
{
    g.fillAll (ConsoleTheme::panel());
    g.setColour (ConsoleTheme::border()); g.drawHorizontalLine (0, 0, static_cast<float> (getWidth()));
}

void PluginBrowser::resized()
{
    auto area = getLocalBounds().reduced (16, 8);
    auto filters = area.removeFromTop (32);
    const bool narrow = getWidth() < 860;
    juce::Rectangle<int> buttons;
    if (! narrow) buttons = filters.removeFromRight (276);
    const int searchWidth = static_cast<int> (filters.getWidth() * .38f);
    search.setBounds (filters.removeFromLeft (searchWidth)); filters.removeFromLeft (8);
    manufacturer.setBounds (filters.removeFromLeft ((filters.getWidth() - 8) / 2)); filters.removeFromLeft (8);
    category.setBounds (filters);
    if (narrow) { area.removeFromTop (5); buttons = area.removeFromTop (30); }
    buttons.removeFromLeft (8); scanButton.setBounds (buttons.removeFromLeft (80)); buttons.removeFromLeft (6);
    retryButton.setBounds (buttons.removeFromLeft (94)); buttons.removeFromLeft (6); loadButton.setBounds (buttons);
    area.removeFromTop (8); progressBar.setBounds (area.removeFromTop (3)); area.removeFromTop (5);
    status.setBounds (area.removeFromBottom (17)); listBox.setBounds (area);
}

int PluginBrowser::getNumRows()
{
    return filteredPlugins.size();
}

void PluginBrowser::paintListBoxItem (int rowNumber,
                                      juce::Graphics& g,
                                      int width,
                                      int height,
                                      bool rowSelected)
{
    if (! juce::isPositiveAndBelow (rowNumber, filteredPlugins.size()))
        return;

    if (rowSelected)
    {
        g.setColour (ConsoleTheme::selection());
        g.fillRoundedRectangle (juce::Rectangle<float> (2.0f, 2.0f, static_cast<float> (width - 4),
                                                        static_cast<float> (height - 4)), 6.0f);
    }

    const auto& p = filteredPlugins.getReference (rowNumber);
    g.setColour (ConsoleTheme::text());
    g.setFont (DCCILocalisation::readableFont (ConsoleTheme::font (13.5f).withStyle ("Medium"), p.name));
    g.drawText (p.name, 10, 5, width - 20, 20, juce::Justification::centredLeft, true);

    g.setColour (ConsoleTheme::secondary());
    g.setFont (DCCILocalisation::readableFont (ConsoleTheme::font (11.0f), p.manufacturerName + p.pluginFormatName));
    g.drawText (p.manufacturerName + "  -  " + p.pluginFormatName,
                10, 25, width - 20, 17, juce::Justification::centredLeft, true);
}

void PluginBrowser::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    if (juce::isPositiveAndBelow (row, filteredPlugins.size()))
        loadSelected();
}

void PluginBrowser::selectedRowsChanged (int row)
{
    loadButton.setEnabled (canLoad && ! host->isScanning() && ! host->isBusy() && ! loadingPlugin
                           && juce::isPositiveAndBelow (row, filteredPlugins.size()));
}

void PluginBrowser::timerCallback()
{
    updateScanControls();
    progressValue = host->getScanProgress();
    status.setText (text (host->getScanStatus()), juce::dontSendNotification);

    if (! host->isScanning())
    {
        stopTimer();
        // Also refresh after an early scanner failure, when onFinished is not sent.
        displayedRegistryRevision = std::numeric_limits<std::uint64_t>::max();
        changeListenerCallback (host);
    }
}

void PluginBrowser::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &preferences.get()) { refreshLanguage(); return; }
    updateScanControls();
    if (host->isScanning())
    {
        startTimerHz (12);
        return;
    }
    selectedRowsChanged (listBox.getSelectedRow());
    if (displayedRegistryRevision == host->getRegistryRevision())
        return;
    displayedRegistryRevision = host->getRegistryRevision();

    loadButton.setButtonText (text ("Add"));

    allPlugins.clearQuick();
    for (const auto& p : host->getKnownPluginList().getTypes())
    {
        // Scan counts describe the default layout, including sidechain buses.
        // Negotiate and validate the actual main speaker layout when loading.
        if (! p.isInstrument)
            allPlugins.add (p);
    }

    allCategories = DCCICategories::forCatalogue (allPlugins);
    rebuildManufacturerMenu();
    rebuildCategoryMenu();
    refreshFilters();
    const auto scanStatus = host->getScanStatus();
    const bool failed = scanStatus.containsIgnoreCase ("failed") || scanStatus.containsIgnoreCase ("missing")
        || scanStatus.containsIgnoreCase ("unavailable") || scanStatus.containsIgnoreCase ("format errors") || scanStatus == "Scan stopped";
    status.setText (failed ? text (scanStatus) : format ("{0} effects - {1} skipped", juce::String (allPlugins.size()),
        juce::String (host->getKnownPluginList().getBlacklistedFiles().size())), juce::dontSendNotification);
}

void PluginBrowser::updateScanControls()
{
    const bool scanning = host->isScanning();
    scanButton.setButtonText (text (scanning ? "Stop" : "Scan"));
    retryButton.setEnabled (! scanning);
    if (scanning) loadButton.setEnabled (false);
}

void PluginBrowser::showSettings()
{
    juce::PopupMenu settings;
    settings.setLookAndFeel (&getLookAndFeel());
    settings.addSectionHeader (text ("Plugin settings"));
    settings.addItem (1, text ("Clear plugin cache"), ! host->isScanning());
    juce::Component::SafePointer<PluginBrowser> safe (this);
    settings.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&settingsButton), [safe] (int choice)
    {
        if (safe == nullptr || choice != 1) return;
        juce::String error;
        const bool ok = safe->host->clearPluginCache (error);
        safe->displayedRegistryRevision = std::numeric_limits<std::uint64_t>::max();
        safe->changeListenerCallback (safe->host);
        safe->status.setText (text (ok ? "Cache cleared - Scan to rebuild" : error), juce::dontSendNotification);
    });
}

void PluginBrowser::rebuildCategoryMenu()
{
    const auto previous = category.getSelectedId();
    juce::StringArray names;
    for (const auto& categories : allCategories)
        names.addArray (categories);
    names.removeDuplicates (true);
    names.sort (true);
    category.clear (juce::dontSendNotification);
    category.addItem (text ("All categories"), 1);
    int id = 2;
    categoryNames = names;
    for (const auto& name : names) category.addItem (text (name), id++);
    category.setSelectedId (juce::jlimit (1, juce::jmax (1, names.size() + 1), previous), juce::dontSendNotification);
}

void PluginBrowser::rebuildManufacturerMenu()
{
    const auto previous = manufacturer.getText();

    juce::StringArray names;
    for (const auto& p : allPlugins)
        if (p.manufacturerName.isNotEmpty())
            names.addIfNotAlreadyThere (p.manufacturerName);
    names.sort (true);

    manufacturer.clear (juce::dontSendNotification);
    manufacturer.addItem (text ("All manufacturers"), 1);

    int id = 2;
    for (const auto& name : names)
        manufacturer.addItem (name, id++);

    const auto previousIndex = names.indexOf (previous);
    manufacturer.setSelectedId (previousIndex >= 0 ? previousIndex + 2 : 1, juce::dontSendNotification);
}

void PluginBrowser::refreshFilters()
{
    filteredPlugins.clearQuick();

    const auto needle = search.getText().trim().toLowerCase();
    const auto selectedManufacturer = manufacturer.getSelectedId() <= 1 ? juce::String() : manufacturer.getText();
    const auto selectedCategory = category.getSelectedId() <= 1 ? juce::String() : categoryNames[category.getSelectedId() - 2];
    listBox.deselectAllRows();

    for (int i = 0; i < allPlugins.size(); ++i)
    {
        const auto& p = allPlugins.getReference (i);
        const bool manufacturerMatches = selectedManufacturer.isEmpty()
                                      || p.manufacturerName == selectedManufacturer;

        const auto& categories = allCategories.getReference (i);
        const bool categoryMatches = selectedCategory.isEmpty() || categories.contains (selectedCategory);
        juce::StringArray localCategories;
        for (const auto& name : categories) localCategories.add (text (name));
        const auto haystack = (p.name + " " + p.manufacturerName + " " + p.category
                              + " " + categories.joinIntoString (" ") + " " + localCategories.joinIntoString (" ")).toLowerCase();
        const bool textMatches = needle.isEmpty() || haystack.contains (needle);

        if (manufacturerMatches && categoryMatches && textMatches)
            filteredPlugins.add (p);
    }

    std::sort (filteredPlugins.begin(), filteredPlugins.end(),
               [] (const juce::PluginDescription& a, const juce::PluginDescription& b)
               {
                   return a.name.compareIgnoreCase (b.name) < 0;
               });

    listBox.updateContent();
    listBox.repaint();
    loadButton.setEnabled (canLoad && ! host->isScanning() && ! host->isBusy() && ! loadingPlugin
                           && juce::isPositiveAndBelow (listBox.getSelectedRow(), filteredPlugins.size()));
}

void PluginBrowser::loadSelected()
{
    if (! canLoad || host->isScanning() || host->isBusy() || loadingPlugin)
        return;

    const int row = listBox.getSelectedRow();
    if (! juce::isPositiveAndBelow (row, filteredPlugins.size()))
        return;

    const auto description = filteredPlugins.getReference (row);
    loadingPlugin = true;
    loadButton.setEnabled (false);
    status.setText (format ("Adding {0}...", description.name), juce::dontSendNotification);

    juce::Component::SafePointer<PluginBrowser> safe (this);
    const auto generation = hostGeneration;
    host->addPluginAsync (description, [safe, generation, name = description.name] (bool ok, const juce::String& error)
    {
        if (safe != nullptr && safe->hostGeneration == generation)
        {
            safe->loadingPlugin = false;
            safe->loadButton.setEnabled (! safe->host->isScanning()
                && juce::isPositiveAndBelow (safe->listBox.getSelectedRow(),
                                              safe->filteredPlugins.size()));
            safe->status.setText (ok ? format ("Added {0}", name) : format ("Add failed: {0}", text (error)),
                                  juce::dontSendNotification);
        }
    });
}

void PluginBrowser::refreshLanguage()
{
    DCCILocalisation::bindStaticText (*this);
    updateScanControls(); loadButton.setButtonText (text ("Add"));
    rebuildManufacturerMenu(); rebuildCategoryMenu();
    if (displayedLanguage != DCCILocalisation::currentLanguage.load())
    { displayedLanguage = DCCILocalisation::currentLanguage.load(); displayedRegistryRevision = std::numeric_limits<std::uint64_t>::max(); }
    changeListenerCallback (host); repaint();
}
