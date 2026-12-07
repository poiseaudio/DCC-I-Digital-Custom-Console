# Grouped plugins — DCC-I 2.0.2

Assign the tracks to the same DCC-I color group, then enable **Link group → Plugin insertion, reordering, removal, bypass and parameters**. Insertion, reordering, removal, per-plugin wrapper bypass and parameters share this one option; reordering has no separate switch. The option is off in existing sessions unless explicitly enabled. Link all controls also enables it. Turning it on does not align existing chains or overwrite their settings.

Adding a plugin appends an independent processing instance to each linked member's own chain. Other tracks may have different chain lengths. No missing slots are filled and no existing effects are moved or replaced to make the chains match. The copies use the source plugin's initial settings and keep independent instance identities, automation slots, aliases and wrapper control-link assignments. No group-created native editor opens in the background; the normal selected-chain UI remains unchanged.

Parameter changes use absolute normalized values and follow only at the same zero-based chain index, with the same format, plugin identifier/file, manufacturer, name, version and native parameter key. Display aliases do not determine plugin identity. A different plugin, missing slot, other slot or changed native parameter mapping is skipped. Read-only meters are excluded. A control declared nonautomatable by the plugin can still follow when it is writable through the native parameter interface. Private controls that the plugin does not expose cannot be linked.

Example: X and Y contain EQ / compressor / saturator, while Z contains EQ / compressor. A saturator adjustment or wrapper bypass on Y follows on X; Z is skipped. Adding a new effect appends it to all three. If it lands in slot 4 on X/Y and slot 3 on Z, the new effect on Z stays independent of those in slot 4.

The wrapper's Bypass button links both bypass and re-enable, using exact plugin identity and slot. Repeated toggles coalesce to the latest requested state. Pending jobs retain source and target instance IDs and generation checks, so reordering/replacement cannot redirect an old command to another occurrence. Busy members are retried within the existing 60-second queue deadline; other members continue. New group copies inherit wrapper bypass and catch up to its latest value when the same slot still matches. Bypass updates the normal chain latency/PDC and local history. The standalone companion sends explicit bypass intent, keeping local Undo/Redo separate from a new linked edit.

Reordering uses the source slot, destination slot and exact plugin identity. A peer moves an instance only when the instance at its corresponding source slot matches; the destination must also be valid for that peer's chain. A shorter chain, different plugin or mismatched repeated instance is skipped rather than searched elsewhere. Consecutive queued moves and removals are projected onto the peer's pending slot layout so rapid operations retain their intended instance and order. Received moves use the normal local chain edit/history path and do not recursively announce another group move.

Removing a plugin removes a peer's instance only when its exact plugin identity and slot match. A missing slot, a different plugin in that slot, or the same plugin in another slot is skipped. Aliases are ignored for identity matching. Pending deletions retain the peer instance ID and their order, so rapid deletions follow the resulting slot shifts and a manual reorder cannot redirect a queued deletion onto another occurrence. Removing a source effect also cancels its waiting group copies; a matching copy already loading is removed after it finishes, under the same slot/identity check. Ungrouping, disabling the link, project changes or native-load failures can cancel pending edits.

Chain paste, automation assignment and renaming remain local edits. Undo/Redo remains local to each track: restoring a deleted plugin with Undo does not insert it again on the other members, and undoing a move does not broadcast another move. The standalone companion transports explicit insertion/move/removal/bypass actions separately from saved state, so Undo/Redo or an arbitrary state difference does not become a new linked command. Loading failures or channels busy for more than 60 seconds are skipped and reported in the Link group tooltip. Retry the edit explicitly if needed. With mismatched chains, a previously linked control resumes following when exact type and slot match again.

## Temporarily bypassing group links

The compact chain-and-pause button beside **Link group** is **Temporarily Bypass Group Link**. It applies to every enabled group-link category on that channel, including fader/output, pan, Solo/Mute and grouped plugins. While active:

- edits on that channel are not sent to its group peers;
- edits from its group peers are not applied to that channel;
- group membership and all selected link options remain unchanged;
- pending group edits involving that channel are cancelled as tracking refreshes; and
- edits made while suspended are not replayed when the button is switched off.

The button's active icon uses the same yellow as Solo. This is a runtime-only suspension, not an audio bypass. It is not written into the project and does not trigger a project-modified notification. Removing the group or disabling all links clears the suspension. The standalone companion synchronizes the same runtime state with its DAW source.

The channel flag and painted state update immediately on click. Rebuilding grouped-plugin parameter baselines is deferred to the next UI turn, avoiding a synchronous scan of thousands of exposed controls in the click handler.

## Scope, timing and resources

The link is scoped to the existing DCC-I group/session directory, bank and DAW project namespace. It does not cross separate DAW processes or unrelated plugin-format endpoints. The standalone companion sends its edits to the DAW source, where insertion/reordering/removal/control changes are dispatched. Unviewed companion chains do not load extra editors just for grouping. Keep app and plugins on 2.0.2 together.

Avoid conflicting automation on the same linked parameter on multiple members. The audio callback only marks bounded atomic flags. The UI timer coalesces rapid updates (normally about 30 Hz), sends changed controls only, suppresses feedback, and starts at most one insertion, reorder, removal or bypass change per 20 ms UI turn. Group edit queues share a 1024-entry bound. An idle group allocates no control packets. Loading and native parameter calls happen outside registry/audio locks. A busy member does not block other members, and its queued edits retain their order. No additional audio buffer, lookahead, oversampling or DSP algorithm is introduced. This is group editing, not sample-accurate cross-track automation distribution; use each track's DAW automation lanes when that timing is required.

Each group copy is a real plugin instance on its own track and consumes that plugin's normal CPU/RAM. The link cannot make a heavy third-party chain cost the same as one instance. Native plugin loading/setter behavior can still stall a UI or fail; ordinary C++ exception isolation cannot recover a native crash or a plugin that never returns. Native Mac/Windows DAW testing remains necessary.

Pre-Space FX continues to mean preprocessing **before reverb, delay and other spatial effects**. Its six translations, tooltip and history labels have been reviewed for that scope. English branding remains Pre-Space FX; the actual DSP is unchanged.
