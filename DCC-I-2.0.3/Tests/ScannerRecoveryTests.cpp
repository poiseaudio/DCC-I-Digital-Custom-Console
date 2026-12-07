#include "../Source/PluginScanner.h"
#include "../Source/PluginRegistry.h"
#include "../Source/ScanPolicy.h"
#include <iostream>
#include <stdexcept>

namespace
{
void check (bool value, const char* why) { if (! value) throw std::runtime_error (why); }
void run (PluginScanner& scanner, bool full)
{
    scanner.start (full);
    const double deadline = juce::Time::getMillisecondCounterHiRes() + 15000;
    while (scanner.isScanning() && juce::Time::getMillisecondCounterHiRes() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    check (! scanner.isScanning(), "scanner did not finish"); scanner.stop();
}
std::unique_ptr<juce::KnownPluginList> read()
{
    auto list = std::make_unique<juce::KnownPluginList>(); if (auto xml = juce::parseXML (DCCIFiles::pluginRegistry())) list->recreateFromXml (*xml); return list;
}
}
int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    try
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("dcci-scanner-203", "");
        root.createDirectory(); DCCIFiles::testRoot() = root; ::setenv ("DCCI_TEST_ROOT", root.getFullPathName().toRawUTF8(), 1);
        const auto cleanup = juce::ScopeGuard ([root] { root.deleteRecursively(); });
        const auto support = DCCIFiles::supportDirectory(); support.createDirectory();
        juce::KnownPluginList initial; juce::XmlElement templates ("TEMPLATES");
        const auto shellFile = root.getChildFile ("WaveShell1-VST3 17.4.vst3"); shellFile.createDirectory();
        const juce::String shell = shellFile.getFullPathName();
        const auto oldShell = root.getChildFile ("WaveShell1-VST3 16.0.vst3").getFullPathName();
        for (int i = 0; i < 5; ++i)
        {
            juce::PluginDescription d; d.name = i < 3 ? "Waves test " + juce::String (i) : i == 3 ? "dearVR EXOVERB" : "DCC-I";
            d.pluginFormatName = "VST3"; d.fileOrIdentifier = i < 3 ? shell : i == 3 ? "/fixtures/dearVR EXOVERB.vst3" : "/fixtures/DCC-I.vst3";
            d.manufacturerName = "Fixture"; d.uniqueId = i + 1; d.numInputChannels = d.numOutputChannels = 2;
            if (i == 0) { auto stale = d; stale.fileOrIdentifier = oldShell; initial.addType (stale); }
            if (auto xml = d.createXml()) templates.addChildElement (xml.release());
        }
        initial.addToBlacklist ("/fixtures/dearVR EXOVERB.vst3");
        auto old = initial.createXml(); old->setAttribute ("dcciScanRevision", 202); DCCIFiles::pluginRegistry().replaceWithText (old->toString());
        support.getChildFile ("templates.xml").replaceWithText (templates.toString());
        const auto worker = DCCIFiles::scanWorker();
        worker.replaceWithText (R"PY(#!/usr/bin/env python3
import pathlib,sys,xml.etree.ElementTree as ET
root=pathlib.Path(__file__).parent
if sys.argv[1]=='--self-test': sys.exit(0)
output=pathlib.Path(sys.argv[-1])
templates=ET.parse(root/'templates.xml').getroot()
if sys.argv[1]=='--list':
    xml=ET.Element('DCCI_LIST')
    ids=['/fixtures/bad0.vst3','/fixtures/bad1.vst3','/fixtures/bad2.vst3']
    ids+=list(dict.fromkeys(p.attrib['file'] for p in templates))
    for name in ids: ET.SubElement(xml,'ITEM',id=name)
else:
    name=sys.argv[3]
    if '/bad' in name: sys.exit(42)
    xml=ET.Element('DCCI_SCAN')
    empty=(root/'empty-shell').exists() and 'WaveShell' in name
    if not empty:
        for p in templates:
            if p.attrib['file']==name: xml.append(p)
output.write_text(ET.tostring(xml,encoding='unicode'))
)PY", false, false, "\n");
        check (worker.setExecutePermission (true), "test worker permissions");
        juce::ChildProcess probe; const bool started = probe.start ({ worker.getFullPathName(), "--self-test" });
        probe.waitForProcessToFinish (3000);
        std::cerr << "Worker " << worker.getFullPathName() << " started=" << started << " code=" << probe.getExitCode() << " output=" << probe.readAllProcessOutput() << "\n";
        juce::AudioPluginFormatManager manager; manager.addFormat (std::make_unique<juce::VST3PluginFormat>());
        PluginScanner scanner (manager); run (scanner, false);
        auto list = read(); std::cerr << "Scanner status: " << scanner.getStatus() << "\n" << DCCIFiles::scanReport().loadFileAsString() << "\nTypes: " << list->getTypes().size() << "\n"; check (list->getTypes().size() == 5, "three failures or old cache hid later plugins/shell members");
        bool self = false, legacy = false; for (const auto& d : list->getTypes()) { self |= d.name == "DCC-I"; legacy |= d.name == "dearVR EXOVERB"; }
        check (self && legacy, "self/legacy discovery missing");
        for (const auto& d : list->getTypes()) check (d.fileOrIdentifier != oldShell, "obsolete Waves path hid the current scanned entry");
        check (juce::parseXML (DCCIFiles::pluginRegistry())->getIntAttribute ("dcciScanRevision") == 203, "cache migration incomplete");
        support.getChildFile ("empty-shell").replaceWithText ("empty"); run (scanner, false); list = read();
        check (list->getTypes().size() == 5, "empty WaveShell response erased working entries");
        check (DCCIFiles::scanReport().loadFileAsString().contains ("returned no results"), "empty shell was treated as success");
        support.getChildFile ("empty-shell").deleteFile(); run (scanner, true); list = read();
        check (list->getTypes().size() == 5 && ! list->getBlacklistedFiles().contains (shell), "full rescan did not recover shell");
        check (PluginScanPolicy::timeoutMs (shell) == 300000 && PluginScanPolicy::timeoutMs ("effect.vst3") == 90000, "shell timeout policy");
        std::cout << "Scanner migration, three-failure recovery, shell enumeration/preservation, rescan and self-discovery passed\n"; return 0;
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
