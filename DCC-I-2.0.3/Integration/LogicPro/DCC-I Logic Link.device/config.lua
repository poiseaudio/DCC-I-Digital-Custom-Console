-- DCC-I Logic Link 1.0.3 preview. Copyright (c) 2026 Poise Audio.
-- Original device profile; no controller-vendor profile or binary is bundled.
-- Logic's MIDI Device Script host supplies the constants below.
-- Keep this surface in its OWN control-surface group, with bank offset zero.

local strip_count = 256
local path = '/dcci/logic/v1/'

local function add(items, id, name, parameter, address, track, mode)
    local item = {
        controlID = id,
        name = name,
        trackParam = parameter,
        CSTrack = true,
        faderBankTrack = track,
        valueMode = mode,
        OSCValueChange = address
    }
    items[#items + 1] = item
    return item
end

function controller_info()
    -- Fail explicitly on an incompatible script host rather than silently
    -- generate unassigned controls that look like a working connection.
    assert(AUVOLUME and AUPAN and CS_MUTE and CS_SOLO and CS_NAME,
           'DCC-I: required Logic mixer assignments are unavailable')
    assert(ACS_CURMODEFADERBANK and ABT_BYONE and kAssignDirect and kAssignScaled,
           'DCC-I: required Logic bank assignments are unavailable')

    local items = {{
        controlID = 1,
        name = 'DCC-I bank position',
        CSGroupObj = ACS_CURMODEFADERBANK,
        bankType = ABT_BYONE,
        valueMode = kAssignDirect,
        OSCValueChange = path .. 'bank'
    }}

    for track = 0, strip_count - 1 do
        local base = 100 + track * 8
        local p = path .. 'strip/' .. (track + 1) .. '/'
        -- Send full names before values when the surface initializes. The
        -- companion deliberately refuses truncated or ambiguous matches.
        local label = add(items, base, 'DCC-I track ' .. (track + 1), CS_NAME, nil, track, kAssignDirect)
        label.OSCValueString = p .. 'name'

        local volume = add(items, base + 1, 'DCC-I volume ' .. (track + 1), AUVOLUME, p .. 'volume', track, kAssignScaled)
        volume.OSCValueString = p .. 'volume/value'
        volume.OSCTouched = p .. 'volume/touched'
        volume.paramName = '@tp'

        local pan = add(items, base + 2, 'DCC-I pan ' .. (track + 1), AUPAN, p .. 'pan', track, kAssignScaled)
        pan.OSCTouched = p .. 'pan/touched'
        -- Absolute boolean assignments: repeated feedback/commands must never
        -- toggle Solo or Mute back off by accident.
        add(items, base + 3, 'DCC-I solo ' .. (track + 1), CS_SOLO, p .. 'solo', track, kAssignDirect)
        add(items, base + 4, 'DCC-I mute ' .. (track + 1), CS_MUTE, p .. 'mute', track, kAssignDirect)
    end

    return {
        model = 'DCC-I Logic Link',
        manufacturer = 'Poise Audio',
        OSC_pattern = 'PoiseAudioDCCILogicLink.*',
        version = 1,
        copyright = 'Copyright (c) 2026 Poise Audio',
        items = items
    }
end

function controller_version() return '1.0.3' end
function CSFeedback() return 20 end
function CSLabelSize() return 2048 end
