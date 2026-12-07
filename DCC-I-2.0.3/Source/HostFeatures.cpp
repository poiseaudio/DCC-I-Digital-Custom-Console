#include "PluginHost.h"
#include <algorithm>

namespace
{
juce::String controlKey (juce::AudioProcessorParameter& parameter, int index)
{
    if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*> (&parameter)) return "id:" + hosted->getParameterID();
    if (auto* identified = dynamic_cast<juce::AudioProcessorParameterWithID*> (&parameter)) return "id:" + identified->paramID;
    return "index:" + juce::String (index) + ":" + parameter.getName (128);
}
int controlIndex (juce::AudioPluginInstance& plugin, const std::string& id)
{
    if (id.empty()) return -1;
    const auto& parameters = plugin.getParameters();
    for (int i = 0; i < parameters.size(); ++i) if (controlKey (*parameters[i], i).toStdString() == id) return i;
    return -1;
}
}

PluginHost::Effect* PluginHost::activeEffect (std::uint64_t id)
{
    for (auto& effect : chain) if (effect.id == id) return &effect;
    return nullptr;
}
const PluginHost::Effect* PluginHost::activeEffect (std::uint64_t id) const
{
    for (const auto& effect : chain) if (effect.id == id) return &effect;
    return nullptr;
}

void PluginHost::setChainLayout (int value)
{
    value = juce::jlimit (-1, 1, value);
    if (isBusy() || value == chainLayout.load()) return;
    flushPendingSettings(); chainLayout.store (value);
    captureHistory ("Set chain layout"); sendChangeMessage();
}

void PluginHost::setPreSpaceSettings (PreSpaceFX::Settings settings, bool record)
{
    settings = PreSpaceFX::sanitise (settings);
    if (shuttingDown.load() || settings == preSpace.settings()) return;
    if (record) flushPendingSettings();
    preSpace.setSettings (settings);
    if (record) captureHistory ("Set Pre-Space FX");
    else publishStateSnapshot();
    sendChangeMessage();
}

juce::ValueTree PluginHost::auxiliaryState() const
{
    juce::ValueTree result ("DCCI_HOST");
    result.setProperty ("chainLayout", chainLayout.load(), nullptr);
    const auto s = preSpace.settings();
    juce::XmlElement xml ("PRE_SPACE");
    xml.setAttribute ("open", s.open); xml.setAttribute ("deesser", s.deesser); xml.setAttribute ("filters", s.filters);
    xml.setAttribute ("frequency", s.frequency); xml.setAttribute ("threshold", s.threshold);
    xml.setAttribute ("ratio", s.ratio); xml.setAttribute ("knee", s.knee);
    xml.setAttribute ("hpPreset", s.hpPreset); xml.setAttribute ("lpPreset", s.lpPreset);
    xml.setAttribute ("hpOrder", s.hpOrder); xml.setAttribute ("lpOrder", s.lpOrder);
    xml.setAttribute ("hpFrequency", s.hpFrequency); xml.setAttribute ("lpFrequency", s.lpFrequency);
    xml.setAttribute ("hpSlope", s.hpSlope); xml.setAttribute ("lpSlope", s.lpSlope);
    result.setProperty ("preSpace", xml.toString(), nullptr);
    result.setProperty ("automationAssignments", serialiseAutomation(), nullptr);
    return result;
}

void PluginHost::restoreAuxiliaryState (const juce::ValueTree& state)
{
    chainLayout.store (juce::jlimit (-1, 1, static_cast<int> (state.getProperty ("chainLayout", -1))));
    PreSpaceFX::Settings s;
    // This path restores a saved chain. Older projects did not store a ratio
    // or knee and must retain the preceding INF:1 / six-dB transfer curve.
    s.ratio = 0; s.knee = 6;
    if (const auto xml = juce::parseXML (state.getProperty ("preSpace").toString()); xml && xml->hasTagName ("PRE_SPACE"))
    {
        s.open = xml->getBoolAttribute ("open"); s.deesser = xml->getBoolAttribute ("deesser"); s.filters = xml->getBoolAttribute ("filters");
        s.frequency = static_cast<float> (xml->getDoubleAttribute ("frequency", 5000));
        s.threshold = static_cast<float> (xml->getDoubleAttribute ("threshold", -24));
        s.ratio = static_cast<float> (xml->getDoubleAttribute ("ratio", 0));
        s.knee = static_cast<float> (xml->getDoubleAttribute ("knee", PreSpaceFX::defaultKnee (s.ratio)));
        s.hpPreset = xml->getIntAttribute ("hpPreset"); s.lpPreset = xml->getIntAttribute ("lpPreset");
        s.hpOrder = xml->getIntAttribute ("hpOrder", 1); s.lpOrder = xml->getIntAttribute ("lpOrder", 1);
        s.hpFrequency = static_cast<float> (xml->getDoubleAttribute ("hpFrequency", 100));
        s.lpFrequency = static_cast<float> (xml->getDoubleAttribute ("lpFrequency", 20000));
        s.hpSlope = static_cast<float> (xml->getDoubleAttribute ("hpSlope", 12));
        s.lpSlope = static_cast<float> (xml->getDoubleAttribute ("lpSlope", 12));
    }
    preSpace.setSettings (s);
    if (state.hasProperty ("automationAssignments") || state.hasType ("DCCI_HOST")) restoreAutomation (state.getProperty ("automationAssignments").toString());
}

std::vector<PluginHost::PluginControl> PluginHost::getPluginControls (std::uint64_t id) const
{
    std::vector<PluginControl> result;
    if (const auto* effect = activeEffect (id); effect && effect->plugin)
    {
        const auto& parameters = effect->plugin->getParameters();
        for (int i = 0; i < parameters.size(); ++i)
        {
            auto& parameter = *parameters[i];
            // Meter categories are readouts, not assignable controls. Include
            // ordinary manual controls even if their DAW automation is disabled.
            if (static_cast<int> (parameter.getCategory()) >= static_cast<int> (juce::AudioProcessorParameter::inputMeter)) continue;
            result.push_back ({ controlKey (parameter, i), parameter.getName (256), parameter.isAutomatable() });
        }
    }
    return result;
}

ControlLinks::Assignment PluginHost::getControlLink (std::uint64_t id, int slot) const
{
    if (const auto* effect = activeEffect (id); effect && juce::isPositiveAndBelow (slot, 4))
        return effect->controlLinks->slots[static_cast<std::size_t> (slot)].assignment;
    return {};
}

void PluginHost::bindControlLinks (Effect& effect)
{
    if (! effect.plugin) return;
    for (auto& slot : effect.controlLinks->slots)
    {
        slot.enabled.store (false); slot.lead.store (-1); slot.follow.store (-1); slot.pending.store (0); slot.pendingAutomated.store (0);
        const int lead = controlIndex (*effect.plugin, slot.assignment.lead);
        const int follow = controlIndex (*effect.plugin, slot.assignment.follow);
        slot.opposite.store (slot.assignment.opposite);
        if (lead >= 0 && follow >= 0 && lead != follow)
        {
            slot.previous.store (effect.plugin->getParameters()[lead]->getValue());
            slot.follow.store (follow); slot.lead.store (lead); slot.enabled.store (slot.assignment.enabled);
        }
        else slot.assignment.enabled = false;
    }
}

juce::String PluginHost::serialiseControlLinks (const ControlLinks& links)
{
    juce::XmlElement xml ("CONTROL_LINKS");
    for (const auto& slot : links.slots)
    {
        auto* item = xml.createNewChildElement ("LINK");
        item->setAttribute ("lead", juce::String (slot.assignment.lead));
        item->setAttribute ("follow", juce::String (slot.assignment.follow));
        item->setAttribute ("opposite", slot.assignment.opposite); item->setAttribute ("enabled", slot.assignment.enabled);
    }
    return xml.toString();
}

void PluginHost::restoreControlLinks (Effect& effect, const juce::ValueTree& item)
{
    effect.alias = item.getProperty ("alias", effect.alias).toString();
    effect.automationUid = item.getProperty ("instanceUid", effect.automationUid).toString();
    std::array<ControlLinks::Assignment, 4> links {};
    if (const auto xml = juce::parseXML (item.getProperty ("controlLinks").toString()); xml && xml->hasTagName ("CONTROL_LINKS"))
    {
        int index = 0;
        for (auto* child = xml->getFirstChildElement(); child && index < 4; child = child->getNextElement())
            if (child->hasTagName ("LINK"))
            {
                auto& link = links[static_cast<std::size_t> (index++)];
                link.lead = child->getStringAttribute ("lead").toStdString(); link.follow = child->getStringAttribute ("follow").toStdString();
                link.opposite = child->getBoolAttribute ("opposite"); link.enabled = child->getBoolAttribute ("enabled");
            }
    }
    if (ControlLinks::hasCycle (links)) links = {};
    for (int i = 0; i < 4; ++i) effect.controlLinks->slots[static_cast<std::size_t> (i)].assignment = links[static_cast<std::size_t> (i)];
    bindControlLinks (effect);
}

bool PluginHost::setControlLink (std::uint64_t id, int index, const ControlLinks::Assignment& assignment, juce::String& error)
{
    auto* effect = activeEffect (id);
    if (! effect || ! juce::isPositiveAndBelow (index, 4) || isBusy())
    { error = "Wait for this channel's current operation to finish."; return false; }
    if (getControlLink (id, index) == assignment) return true;
    const auto controls = getPluginControls (id);
    const auto exists = [&] (const std::string& key)
    { return key.empty() || std::any_of (controls.begin(), controls.end(), [&] (const auto& c) { return c.id.toStdString() == key; }); };
    if (! exists (assignment.lead) || ! exists (assignment.follow))
    { error = "This plugin changed its exposed controls. Assign the link again."; return false; }
    std::array<ControlLinks::Assignment, 4> links;
    for (int i = 0; i < 4; ++i) links[static_cast<std::size_t> (i)] = getControlLink (id, i);
    links[static_cast<std::size_t> (index)] = assignment;
    if (ControlLinks::hasCycle (links)) { error = "A control link cannot feed back into its lead control."; return false; }
    flushPendingSettings();
    effect->controlLinks->slots[static_cast<std::size_t> (index)].assignment = assignment;
    bindControlLinks (*effect); captureHistory ("Edit control link"); sendChangeMessage(); return true;
}

bool PluginHost::toggleControlLink (std::uint64_t id, int index, juce::String& error)
{
    auto value = getControlLink (id, index);
    if (value.lead.empty() || value.follow.empty()) { error = "Assign a lead and follow control first."; return false; }
    value.enabled = ! value.enabled; return setControlLink (id, index, value, error);
}

void PluginHost::drainControlLinks()
{
    if (isBusy() || ignoreHostedChanges.load()) return;
    const bool pending = std::any_of (chain.begin(), chain.end(), [] (const auto& effect)
    {
        return std::any_of (effect.controlLinks->slots.begin(), effect.controlLinks->slots.end(), [] (const auto& slot)
        { return slot.enabled.load() && (slot.pending.load() != 0 || slot.pendingAutomated.load() != 0); });
    });
    if (! pending) return;
    auto keepAlive = weak_from_this().lock();
    ChainEditScope edit (*this);
    // Up to four passes allow an acyclic chain of all four slots to settle in
    // one maintenance turn. Clamping never stores a deferred overshoot.
    for (auto& effect : chain)
        for (int pass = 0; pass < 4; ++pass)
        {
            bool changed = false;
            for (auto& slot : effect.controlLinks->slots)
            {
                const float manual = slot.pending.exchange (0), automated = slot.pendingAutomated.exchange (0);
                const float delta = manual + automated;
                const juce::ScopedValueSetter<bool> origin (applyingAutomation, manual == 0 && automated != 0);
                if (delta == 0 || ! slot.enabled.load()) continue;
                const int follow = controlIndex (*effect.plugin, slot.assignment.follow);
                const auto& parameters = effect.plugin->getParameters();
                if (! juce::isPositiveAndBelow (follow, parameters.size())) continue;
                auto* parameter = parameters[follow];
                const auto followKey = slot.assignment.follow;
                const float previous = parameter->getValue();
                const float next = juce::jlimit (0.0f, 1.0f, previous + (slot.opposite.load() ? -delta : delta));
                if (std::abs (next - previous) < 1e-7f) continue;
                // Follow gestures join the lead's pending native edit history.
                auto* listener = effect.listener.get();
                const auto gesturesBefore = listener ? listener->gestures.load() : 0;
                if (! applyingAutomation) parameter->beginChangeGesture();
                try { parameter->setValueNotifyingHost (next); }
                catch (...) { slot.enabled.store (false); slot.assignment.enabled = false; }
                // A mode parameter can rebuild the parameter tree. Resolve the
                // follow ID afresh before ending the gesture.
                const int current = controlIndex (*effect.plugin, followKey);
                if (! applyingAutomation && current >= 0 && effect.plugin->getParameters()[current] == parameter) parameter->endChangeGesture();
                else if (! applyingAutomation && listener && effect.listener.get() == listener && listener->gestures.load() > gesturesBefore)
                {
                    // A rebuilt native parameter cannot receive its old end
                    // callback. Balance the gesture observed by this host.
                    --listener->gestures; --activeGestures; gestureEnded.store (true);
                }
                changed = true;
            }
            if (! changed) break;
        }
}

PluginHost::AutomationAssignment PluginHost::getAutomationAssignment (int slot) const
{
    return juce::isPositiveAndBelow (slot, HostedAutomationBank::capacity)
        ? automationAssignments[static_cast<std::size_t> (slot)] : AutomationAssignment {};
}
int PluginHost::firstFreeAutomationSlot() const
{
    for (int i = 0; i < HostedAutomationBank::capacity; ++i)
        if (automationAssignments[static_cast<std::size_t> (i)].instance.isEmpty()) return i;
    return -1;
}
juce::String PluginHost::getPluginAlias (std::uint64_t id) const
{
    if (const auto* effect = activeEffect (id)) return effect->alias;
    return {};
}
bool PluginHost::renamePlugin (std::uint64_t id, const juce::String& proposed)
{
    if (isBusy()) return false;
    if (auto* effect = activeEffect (id))
    {
        const auto name = proposed.trim().substring (0, 128);
        if (name == effect->alias) return true;
        flushPendingSettings(); effect->alias = name;
        captureHistory ("Rename plugin"); sendChangeMessage(); return true;
    }
    return false;
}
bool PluginHost::assignAutomation (int slot, std::uint64_t id, const juce::String& parameter, juce::String& error)
{
    if (isBusy() || ! juce::isPositiveAndBelow (slot, HostedAutomationBank::capacity)) return false;
    auto* effect = activeEffect (id);
    const int index = effect && effect->plugin ? controlIndex (*effect->plugin, parameter.toStdString()) : -1;
    if (index < 0) { error = "The plugin parameter is unavailable."; return false; }
    auto* native = effect->plugin->getParameters()[index];
    if (static_cast<int> (native->getCategory()) >= static_cast<int> (juce::AudioProcessorParameter::inputMeter) || ! native->isAutomatable())
    { error = "This parameter cannot be automated."; return false; }
    for (int i = 0; i < HostedAutomationBank::capacity; ++i)
        if (i != slot && automationAssignments[static_cast<std::size_t> (i)].instance == effect->automationUid
            && automationAssignments[static_cast<std::size_t> (i)].parameter == parameter)
        { error = "This parameter is already assigned to an automation slot."; return false; }
    flushPendingSettings(); automationBank->endGesture (slot);
    auto& binding = automationAssignments[static_cast<std::size_t> (slot)];
    binding = { effect->automationUid, parameter, (effect->alias.isNotEmpty() ? effect->alias : effect->plugin->getName()) + " - " + native->getName (256) };
    {
        const juce::SpinLock::ScopedLockType lock (pluginLock);
        auto& target = automationBank->slots[static_cast<std::size_t> (slot)];
        target.effect.store (0); target.pending.store (false);
        const auto current = native->getValue();
        target.value.store (current); target.desired.store (current);
        target.index.store (index); target.effect.store (id);
        // The DAW/controller still holds the slot's old (often zero) value.
        // Publish the existing native setting without writing it back to DSP
        // or creating an automation gesture.
        target.notify.store (true); automationBank->pendingNotifications.store (true);
    }
    refreshAutomationBindings(); captureHistory ("Assign automation"); sendChangeMessage(); return true;
}
void PluginHost::clearAutomation (int slot)
{
    if (isBusy() || ! juce::isPositiveAndBelow (slot, HostedAutomationBank::capacity)) return;
    flushPendingSettings(); automationBank->endGesture (slot); automationAssignments[static_cast<std::size_t> (slot)] = {};
    { const juce::SpinLock::ScopedLockType lock (pluginLock);
      auto& target = automationBank->slots[static_cast<std::size_t> (slot)];
      target.effect.store (0); target.index.store (-1); target.pending.store (false); }
    refreshAutomationBindings(); captureHistory ("Clear automation"); sendChangeMessage();
}
juce::String PluginHost::serialiseAutomation() const
{
    juce::XmlElement xml ("AUTOMATION");
    for (int i = 0; i < HostedAutomationBank::capacity; ++i)
    {
        const auto& binding = automationAssignments[static_cast<std::size_t> (i)];
        if (binding.instance.isEmpty()) continue;
        auto* item = xml.createNewChildElement ("SLOT"); item->setAttribute ("slot", i);
        item->setAttribute ("instance", binding.instance); item->setAttribute ("parameter", binding.parameter); item->setAttribute ("label", binding.label);
    }
    return xml.toString();
}
void PluginHost::restoreAutomation (const juce::String& saved)
{
    std::array<AutomationAssignment, HostedAutomationBank::capacity> restored {};
    if (auto xml = juce::parseXML (saved); xml && xml->hasTagName ("AUTOMATION"))
        for (auto* item = xml->getFirstChildElement(); item; item = item->getNextElement())
        {
            const int slot = item->getIntAttribute ("slot", -1);
            if (! item->hasTagName ("SLOT") || ! juce::isPositiveAndBelow (slot, HostedAutomationBank::capacity)) continue;
            restored[static_cast<std::size_t> (slot)] = { item->getStringAttribute ("instance"), item->getStringAttribute ("parameter"), item->getStringAttribute ("label") };
        }
    automationAssignments = std::move (restored);
}
void PluginHost::refreshAutomationBindings()
{
    const bool reseed = automationBank->assigned.load() == 0;
    int assigned = 0;
    for (int i = 0; i < HostedAutomationBank::capacity; ++i)
    {
        auto& binding = automationAssignments[static_cast<std::size_t> (i)];
        Effect* match = nullptr;
        for (auto& effect : chain) if (binding.instance.isNotEmpty() && effect.automationUid == binding.instance) { match = &effect; break; }
        const int index = match && match->plugin ? controlIndex (*match->plugin, binding.parameter.toStdString()) : -1;
        if (index >= 0)
        {
            ++assigned;
            binding.label = (match->alias.isNotEmpty() ? match->alias : match->plugin->getName()) + " - " + match->plugin->getParameters()[index]->getName (256);
        }
        automationBank->setName (i, binding.instance.isEmpty() ? juce::String() : binding.label);
        auto& target = automationBank->slots[static_cast<std::size_t> (i)];
        const auto id = index >= 0 ? match->id : 0;
        const bool changed = id != target.effect.load() || index != target.index.load();
        // Ordinary saves, aliases and unchanged mappings never take the audio
        // chain lock. Only a real routing edit needs to publish a new target.
        if (changed)
        {
            const juce::SpinLock::ScopedLockType lock (pluginLock);
            target.effect.store (0); target.index.store (index); target.effect.store (id, std::memory_order_release);
        }
        if ((changed || reseed) && index >= 0 && ! target.pending.load())
        {
            const auto current = match->plugin->getParameters()[index]->getValue();
            target.value.store (current); target.desired.store (current);
            target.notify.store (true); automationBank->pendingNotifications.store (true);
        }
        if (index >= 0 && target.pending.load()) automationBank->pendingValues.store (true);
    }
    automationBank->assigned.store (assigned);
}
void PluginHost::drainAutomationValues()
{
    const juce::ScopedValueSetter<bool> origin (applyingAutomation, true);
    if (automationBank->assigned.load() == 0 || ! automationBank->pendingValues.exchange (false)) return;
    for (auto& slot : automationBank->slots)
    {
        if (automationBank->assigned.load() == 0) return;
        const auto id = slot.effect.load(); const int index = slot.index.load();
        if (id == 0 || index < 0 || ! slot.pending.exchange (false, std::memory_order_acquire)) continue;
        if (auto* effect = activeEffect (id); effect && effect->plugin && index < effect->plugin->getParameters().size())
        {
            const auto value = slot.desired.load(); slot.value.store (value);
            effect->plugin->getParameters()[index]->setValueNotifyingHost (value);
            for (auto& lane : effect->lanes) if (lane->plugin && index < lane->plugin->getParameters().size())
                lane->plugin->getParameters()[index]->setValueNotifyingHost (value);
        }
    }
}
