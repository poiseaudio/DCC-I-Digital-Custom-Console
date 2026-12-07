#!/bin/bash
# Collect a running REAPER's thread sample and DCC-I lifecycle logs on macOS.
# No quit, project save, rescan, cache removal or installation is performed.
set -u
umask 077

script_dir="$(cd "$(dirname "$0")" && pwd)"
source_dir="${1:-$script_dir/DCC-I-2.0.3}"
if [[ $# -eq 0 && -f "$script_dir/CMakeLists.txt" ]]; then source_dir="$script_dir"; fi
fixture_root="${DCCI_DIAG_TEST_ROOT:-}"
installed_root="/"
if [[ -n "$fixture_root" ]]; then
    if [[ "$fixture_root" != /* || ! -f "$fixture_root/.dcci-diagnostics-fixture" ]]; then
        printf 'Diagnostics fixture is not marked; nothing was collected.\n' >&2
        exit 2
    fi
    user_dir="$fixture_root/Users/test"
    tools_dir="$fixture_root/usr/bin"
    lsof_tool="$tools_dir/lsof"
    installed_root="$fixture_root"
else
    if [[ "$(uname -s)" != Darwin ]]; then
        printf 'This collector runs on macOS. Run it while REAPER is hanging.\n' >&2
        exit 2
    fi
    user_dir="$HOME"
    tools_dir="/usr/bin"
    lsof_tool="/usr/sbin/lsof"
fi

destination="$user_dir/Desktop"
support_dir="$user_dir/Library/Application Support/Poise Audio/DCC-I"
mkdir -p "$destination" || exit 1
report_dir="$(mktemp -d "$destination/DCC-I-REAPER-Diagnostics-$(date +%Y%m%d-%H%M%S).XXXXXX")" || exit 1
mkdir "$report_dir/Lifecycle" || exit 1
printf 'Collecting REAPER diagnostics. Leave the hung REAPER open until this finishes.\n'

{
    printf 'DCC-I 2.0.3 / Poise Audio — REAPER diagnostics\n'
    date -u '+Collected: %Y-%m-%d %H:%M:%S UTC'
    printf 'Architecture: '
    uname -m
    "$tools_dir/sw_vers" 2>&1 || true
    printf '\nSource folder: %s\n' "$source_dir"
    printf 'Thread samples, DCC-I logs and binary checks are included.\n'
    printf 'Project and audio files are not copied.\n'
} > "$report_dir/Report.txt"

if [[ -f "$script_dir/Check-DCC-I.command" ]]; then
    bash "$script_dir/Check-DCC-I.command" "$source_dir" "$installed_root" > "$report_dir/Installation-check.txt" 2>&1 || true
fi

processes="$("$tools_dir/pgrep" -x 'REAPER|reaper|reaper_host.*' 2>/dev/null || true)"
sample_count=0
for pid in $processes; do
    [[ "$pid" =~ ^[0-9]+$ ]] || continue
    sample_count=$((sample_count + 1))
    [[ "$sample_count" -le 6 ]] || break
    printf 'Sampling REAPER process %s for five seconds...\n' "$pid"
    if ! "$tools_dir/sample" "$pid" 5 1 -file "$report_dir/REAPER-$pid-sample.txt" > "$report_dir/REAPER-$pid-sample-output.txt" 2>&1; then
        printf 'Process %s could not be sampled; its error is included.\n' "$pid" >> "$report_dir/Report.txt"
    fi
    if [[ -x "$lsof_tool" ]]; then
        "$lsof_tool" -b -n -P -p "$pid" -Fn 2>/dev/null \
            | LC_ALL=C grep -E '^n.*(DCC-I\.(vst3|component|app)|reaper_dcci\.(dylib|dll|so))' \
            | LC_ALL=C sort -u > "$report_dir/REAPER-$pid-loaded-DCC-I.txt" || true
    fi
done
if [[ "$sample_count" -eq 0 ]]; then
    printf 'No running REAPER process was found. Reproduce the hang and run this again before force-quitting.\n' \
        | tee -a "$report_dir/Report.txt"
fi

# Only the eight newest DCC-I lifecycle logs, bounded to their last 2,500 lines.
index="$report_dir/lifecycle-index.tmp"
for log in "$support_dir"/shutdown-*.log; do
    [[ -f "$log" && ! -L "$log" ]] || continue
    modified="$("$tools_dir/stat" -f '%m' "$log" 2>/dev/null)" || continue
    printf '%s\t%s\n' "$modified" "$log" >> "$index"
done
if [[ -f "$index" ]]; then
    LC_ALL=C sort -nr "$index" | head -n 8 | while IFS=$'\t' read -r modified log; do
        tail -n 2500 "$log" > "$report_dir/Lifecycle/$(basename "$log")"
    done
    rm -f "$index"
else
    printf 'No DCC-I lifecycle logs were found in %s\n' "$support_dir" >> "$report_dir/Report.txt"
fi

printf '\nIf sampling failed, use Activity Monitor > REAPER > More > Sample Process, then save that report.\n' >> "$report_dir/Report.txt"
if "$tools_dir/ditto" -c -k --sequesterRsrc --keepParent "$report_dir" "$report_dir.zip"; then
    printf '\nDiagnostics saved:\n%s.zip\nAttach that ZIP to the conversation. REAPER is still running.\n' "$report_dir"
else
    printf '\nZIP creation failed. The collected reports remain here:\n%s\n' "$report_dir" >&2
    exit 1
fi
