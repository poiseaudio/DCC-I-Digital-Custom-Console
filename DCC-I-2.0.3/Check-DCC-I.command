#!/bin/bash
# Read-only: compares this source revision, build outputs and standard installs.
# Usage: bash Check-DCC-I.command [path/to/DCC-I-2.0.3]
set -u

script_dir="$(cd "$(dirname "$0")" && pwd)"
source_dir="${1:-$script_dir/DCC-I-2.0.3}"
if [[ $# -eq 0 && -f "$script_dir/CMakeLists.txt" ]]; then source_dir="$script_dir"; fi
# Optional second argument redirects installed paths for fixture verification.
installed_root="${2:-/}"
installed_root="${installed_root%/}"
build_dir="$source_dir/build-mac-dcci"
icon_sha="f9b67166ebd55e14ed02bda7e0febc537fd6a4fa58020321718cade7e9e85a5c"
labels_sha="47af958daa8b4828609f803868af9e80ad6c2202f812a11c52aa43aff9d226ed"

host_sha="571ea2ced0bc041acc8873589657e815d3a6e119a0823f7724ab5ae2b0847474"
audio_sha="d86302fafabb24d45dfbf41a2d49a2d56dc8cb3801afa5c88826f117ea81d902"
host_header_sha="a5166df1c94508adac3469e15631db24aeff2305544fa3ec0d6a9f3ba9e8861a"
snapshot_sha="b148dd45ac35cb8e653b8e3bea30166290e14a7f9ec7f335ffa9c15b8bd9e32e"
bridge_sha="e773b6f0d49c1544101934ecee58e923c0d4e2c091641aae3eb190de8963464d"
runtime_sha="b0675278c34b02f3d271a48eb7dc457feaedd6cefad27106f743f9223933798c"

runtime_files_sha="8789944d97c05f29b6a4fb312c9d7385d9f28b0933243a184263a6ac7a01625e"

features_sha="55432f1e835e902b3fb229ee47a4e04164c300ef038373c0b0c7c7a14938760c"
control_links_sha="f326347ed745a5dd1342d244f5dee0393cfd883c2cad0abbd9eac3365dc143d8"
pre_space_sha="429655c9bf3759652c47bebe622a4bc82878196e622e92def8ba42ef625caaed"

theme_sha="3d4f4c23ccc6cb9c12de0ea3d22d5170750869216d713b664e87415ec09d4ab6"

digest() {
    local value
    value="$(shasum -a 256 "$1" 2>/dev/null)" || return 1
    printf '%s\n' "${value%% *}"
}

printf 'DCC-I installation check (read only)\n'
printf 'DAW fader link: REAPER supported; Logic and Ableton Live bridges are previews requiring setup. See DAW-LINKS.md. No FL Studio bridge.\n'
printf 'DAW order: requires track positions from the host; otherwise use manual DCC-I order.\n\n'
printf 'Source folder: %s\n' "$source_dir"
if [[ -f "$source_dir/CMakeLists.txt" ]] && grep -Fq 'project(DCCI VERSION 2.0.3' "$source_dir/CMakeLists.txt"; then
    if [[ "$(digest "$source_dir/Source/DCCILookAndFeel.cpp")" == "$icon_sha" && "$(digest "$source_dir/Source/ConsoleTheme.h")" == "$theme_sha" ]]; then
        printf 'Updated icon source: MATCHES (connected Undo/Redo, triangle/gear controls, chain-link and DAW-order toggle).\n'
    else
        printf 'Updated icon source: DOES NOT MATCH (older or locally modified source).\n'
    fi
    if [[ "$(digest "$source_dir/Source/ConsoleWidgets.h")" == "$labels_sha" ]]; then
        printf 'Updated post-fader meters / independent fader history / Link group source: MATCHES.\n'
    else
        printf 'Updated post-fader meters / independent fader history / Link group source: DOES NOT MATCH (older or locally modified source).\n'
    fi
    if [[ "$(digest "$source_dir/Source/PluginHost.cpp")" == "$host_sha" && "$(digest "$source_dir/Source/PluginHost.h")" == "$host_header_sha" && "$(digest "$source_dir/Source/AtomicSharedPtr.h")" == "$snapshot_sha" && "$(digest "$source_dir/Source/PluginProcessor.cpp")" == "$audio_sha" ]]; then
        printf 'Updated audio/save/shutdown source: MATCHES.\n'
    else
        printf 'Updated audio/save/shutdown source: DOES NOT MATCH (older or locally modified source).\n'
    fi
    if [[ "$(digest "$source_dir/Source/HostFeatures.cpp")" == "$features_sha" && "$(digest "$source_dir/Source/ControlLinks.h")" == "$control_links_sha" && "$(digest "$source_dir/Source/PreSpaceFX.h")" == "$pre_space_sha" ]]; then
        printf '2.0.3 built-in DSP / control link source: MATCHES.\n'
    else
        printf '2.0.3 built-in DSP / control link source: DOES NOT MATCH (older or locally modified source).\n'
    fi
    if [[ "$(digest "$source_dir/Source/ReaperBridge.cpp")" == "$bridge_sha" && "$(digest "$source_dir/Source/ReaperRuntime.h")" == "$runtime_sha" && "$(digest "$source_dir/Source/ReaperRuntimeFiles.h")" == "$runtime_files_sha" ]]; then
        printf 'Updated REAPER idle-state source: MATCHES (runtime feedback does not edit FX parameters).\n'
    else
        printf 'Updated REAPER idle-state source: DOES NOT MATCH (older or locally modified source).\n'
    fi
else
    printf 'Source folder not found or not a DCC-I 2.0.3 project.\n'
    printf 'Pass its actual path as the first argument to this check.\n'
fi

installed_count=0
check_bundle() {
    local label="$1" bundle="$2" comparison="$3" binary markers hash
    if [[ ! -d "$bundle" ]]; then return; fi
    installed_count=$((installed_count + 1))
    printf '\n%s: %s\n' "$label" "$bundle"
    binary="$bundle/Contents/MacOS/DCC-I"
    if [[ ! -r "$binary" ]]; then
        printf 'Executable missing or unreadable: %s\n' "$binary"
        return
    fi
    if hash="$(digest "$binary")"; then printf 'Executable SHA256: %s\n' "$hash"; fi
    markers="$(strings -a "$binary" 2>/dev/null | LC_ALL=C grep -Eo '(Link groups?([^[:alnum:]_]|$)|Output Trim|Automation Assignments|DAW LINKED|Standalone channel layout|All channels processed|Live plugin analyzer preview|Hosted latency compensation|Put channel before|Put channel after|ui-preferences.xml|Language changes apply to every DCC-I window|Pre-Space FX|Link Controls|Follow global layout|Theme changes apply to every DCC-I window|DeEsser|Jump to|Post-fader output|Change output trim|DAW save snapshot v2|DCC-I Runtime)' | sed -E 's/^(Link groups?)[^[:alnum:]_]$/\1/' | LC_ALL=C sort -u || true)"
    if printf '%s\n' "$markers" | grep -Fxq 'Link group' && printf '%s\n' "$markers" | grep -Fxq 'Automation Assignments'; then
        printf 'Updated UI markers: PRESENT (Link group + Automation Assignments).\n'
    else
        printf 'Updated UI markers: NOT BOTH FOUND (may be an older build).\n'
    fi
    if printf '%s\n' "$markers" | grep -Fxq 'ui-preferences.xml' && printf '%s\n' "$markers" | grep -Fxq 'Language changes apply to every DCC-I window'; then
        printf '2.0.3 Settings / languages / shared layout: PRESENT.\n'
    else
        printf '2.0.3 Settings / languages / shared layout: NOT BOTH FOUND (rebuild the 2.0.3 kit).\n'
    fi
    if printf '%s\n' "$markers" | grep -Fxq 'Theme changes apply to every DCC-I window' && printf '%s\n' "$markers" | grep -Fxq 'DeEsser' && printf '%s\n' "$markers" | grep -Fxq 'Jump to'; then
        printf '2.0.3 corrected UI / Dark-Light themes: PRESENT.\n'
    else
        printf '2.0.3 corrected UI / Dark-Light themes: INCOMPLETE (rebuild and install the corrected kit).\n'
    fi
    if printf '%s\n' "$markers" | grep -Fxq 'Pre-Space FX' && printf '%s\n' "$markers" | grep -Fxq 'Link Controls' && printf '%s\n' "$markers" | grep -Fxq 'Follow global layout'; then
        printf '2.0.3 Pre-Space FX / control links / per-chain layout: PRESENT.\n'
    else
        printf '2.0.3 Pre-Space FX / control links / per-chain layout: INCOMPLETE (rebuild and install the 2.0.3 kit).\n'
    fi
    if printf '%s\n' "$markers" | grep -Fxq 'Change output trim'; then
        printf 'Independent output fader history marker: PRESENT.\n'
    else
        printf 'Independent output fader history marker: NOT FOUND.\n'
    fi
    if printf '%s\n' "$markers" | grep -Fxq 'Live plugin analyzer preview'; then
        printf 'Live plugin analyzer preview: PRESENT.\n'
    else
        printf 'Live plugin analyzer preview: NOT FOUND (rebuild and install both app and DAW plugin).\n'
    fi
    if printf '%s\n' "$markers" | grep -Fxq 'Hosted latency compensation'; then
        printf 'Hosted latency compensation revision: PRESENT.\n'
    else
        printf 'Hosted latency compensation revision: NOT FOUND (rebuild the updated kit).\n'
    fi
    if printf '%s\n' "$markers" | grep -Fxq 'Put channel before' && printf '%s\n' "$markers" | grep -Fxq 'Put channel after'; then
        printf 'Manual before/after channel submenus: PRESENT.\n'
    else
        printf 'Manual before/after channel submenus: NOT BOTH FOUND (rebuild the updated kit).\n'
    fi
    if printf '%s\n' "$markers" | grep -Fxq 'All channels processed'; then
        printf 'Automatic multichannel wrapper marker: PRESENT.\n'
    else
        printf 'Automatic multichannel wrapper marker: NOT FOUND (rebuild the updated kit).\n'
    fi
    if printf '%s\n' "$markers" | grep -Fxq 'Standalone channel layout'; then
        printf 'Multichannel UI marker: PRESENT.\n'
    else
        printf 'Multichannel UI marker: NOT FOUND (an earlier build may be installed).\n'
    fi
    if printf '%s\n' "$markers" | grep -Fxq 'Post-fader output'; then
        printf 'Post-fader meter UI marker: PRESENT.\n'
    else
        printf 'Post-fader meter UI marker: NOT FOUND (an earlier build may be installed).\n'
    fi
    if printf '%s\n' "$markers" | grep -Fxq 'DAW save snapshot v2' && printf '%s\n' "$markers" | grep -Fxq 'DCC-I Runtime'; then
        printf 'REAPER idle/save revision markers: PRESENT.\n'
    else
        printf 'REAPER idle/save revision markers: NOT BOTH FOUND (an earlier build may be installed).\n'
    fi
    if [[ -n "$markers" ]]; then printf 'Detected labels:\n%s\n' "$markers"; fi
    if [[ -r "$comparison" ]]; then
        if cmp -s "$binary" "$comparison"; then
            printf 'Matches this source folder\047s built executable: YES.\n'
        else
            printf 'Matches this source folder\047s built executable: NO.\n'
        fi
    else
        printf 'No build executable to compare at: %s\n' "$comparison"
    fi
}

check_bundle 'System AU' "$installed_root/Library/Audio/Plug-Ins/Components/DCC-I.component" "$build_dir/DCCI_artefacts/Release/AU/DCC-I.component/Contents/MacOS/DCC-I"
check_bundle 'System VST3' "$installed_root/Library/Audio/Plug-Ins/VST3/DCC-I.vst3" "$build_dir/DCCI_artefacts/Release/VST3/DCC-I.vst3/Contents/MacOS/DCC-I"
check_bundle 'Standalone app' "$installed_root/Applications/DCC-I.app" "$build_dir/DCCI_artefacts/Release/Standalone/DCC-I.app/Contents/MacOS/DCC-I"

if [[ -z "$installed_root" ]]; then
    check_bundle 'Additional per-user AU (possible duplicate)' "$HOME/Library/Audio/Plug-Ins/Components/DCC-I.component" "$build_dir/DCCI_artefacts/Release/AU/DCC-I.component/Contents/MacOS/DCC-I"
    check_bundle 'Additional per-user VST3 (possible duplicate)' "$HOME/Library/Audio/Plug-Ins/VST3/DCC-I.vst3" "$build_dir/DCCI_artefacts/Release/VST3/DCC-I.vst3/Contents/MacOS/DCC-I"
    check_bundle 'Additional per-user app (possible duplicate)' "$HOME/Applications/DCC-I.app" "$build_dir/DCCI_artefacts/Release/Standalone/DCC-I.app/Contents/MacOS/DCC-I"
fi
if [[ "$installed_count" -eq 0 ]]; then printf '\nNo DCC-I bundles found at the checked installation paths.\n'; fi

check_bridge() {
    local label="$1" binary="$2" comparison="$3" hash
    if [[ ! -r "$binary" ]]; then return; fi
    printf '\n%s: %s\n' "$label" "$binary"
    if hash="$(digest "$binary")"; then printf 'Executable SHA256: %s\n' "$hash"; fi
    if strings -a "$binary" 2>/dev/null | LC_ALL=C grep -Fq 'DCC-I Runtime '; then
        printf 'REAPER runtime bridge marker: PRESENT.\n'
    else
        printf 'REAPER runtime bridge marker: NOT FOUND (an earlier bridge may be installed).\n'
    fi
    if [[ -r "$comparison" ]]; then
        if cmp -s "$binary" "$comparison"; then
            printf 'Matches this source folder\047s built bridge: YES.\n'
        else
            printf 'Matches this source folder\047s built bridge: NO.\n'
        fi
    fi
}
bridge_comparison="$build_dir/DCCIReaperBridge_artefacts/Release/reaper_dcci.dylib"
check_bridge 'Shared REAPER bridge' "$installed_root/Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib" "$bridge_comparison"
if [[ -z "$installed_root" ]]; then
    check_bridge 'Per-user REAPER bridge' "$HOME/Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib" "$bridge_comparison"
fi

if [[ -z "$installed_root" && -x /usr/sbin/lsof ]]; then
    printf '\nDCC-I and bridge paths open in running Logic, FL Studio or REAPER processes:\n'
    loaded_paths="$(/usr/sbin/lsof -b -n -P -c Logic -c 'FL Studio' -c FLStudio -c AUHosting -c REAPER -Fn 2>/dev/null | LC_ALL=C grep -E '^n.*/(DCC-I\.|reaper_dcci\.dylib)' | LC_ALL=C sort -u || true)"
    if [[ -n "$loaded_paths" ]]; then printf '%s\n' "$loaded_paths"; else printf 'None reported (the DAW may be closed, or its loaded image may not be listed).\n'; fi
fi
printf '\nChecks finished. No files, plugins or settings were changed.\n'
