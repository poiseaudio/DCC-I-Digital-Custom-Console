#!/bin/bash
# Collect installation errors and binary metadata; do not reinstall, run
# plugins, clear caches, quit DAWs, or change any existing files/settings.
set -u
umask 077
fixture_root="${DCCI_INSTALL_DIAG_TEST_ROOT:-}"
if [[ -n "$fixture_root" ]]; then
  if [[ "$fixture_root" != /* || "$fixture_root" == / || ! -f "$fixture_root/.dcci-install-diagnostics-fixture" ]]; then
    echo "Unmarked diagnostics fixture; nothing was collected." >&2; exit 2
  fi
  installed_root="$fixture_root"
  user_dir="$fixture_root/Users/test"
  tools_dir="$fixture_root/usr/bin"
else
  if [[ "$(uname -s)" != Darwin ]]; then echo "Run this diagnostic on the Mac where installation failed."; exit 2; fi
  if [[ "$(id -u)" -eq 0 ]]; then echo "Run this as your normal Mac user, without sudo."; exit 2; fi
  installed_root=""
  user_dir="$HOME"
  tools_dir=/usr/bin
fi
mkdir -p "$user_dir/Desktop" || exit 1
report_dir="$(mktemp -d "$user_dir/Desktop/DCC-I-Install-Diagnostics-$(date +%Y%m%d-%H%M%S).XXXXXX")" || exit 1
report="$report_dir/Report.txt"
{
  echo "DCC-I 2.0.3 / Poise Audio — macOS installation diagnostic"
  date -u '+Collected: %Y-%m-%d %H:%M:%S UTC'
  "$tools_dir/sw_vers" 2>&1 || true
  printf 'Shell architecture: '; uname -m
  printf 'Apple silicon hardware (1=yes): '; "$tools_dir/sysctl" -n hw.optional.arm64 2>&1 || true
  printf 'Shell translated by Rosetta: '; "$tools_dir/sysctl" -n sysctl.proc_translated 2>&1 || true
  printf '\nRequested deployment targets: Intel 10.12+, Apple silicon 11.0+.\n'
  printf 'Installed files below may belong to an earlier/partially installed build.\n'
  for binary in "$installed_root/Applications/DCC-I.app/Contents/MacOS/DCC-I" \
                "$installed_root/Library/Audio/Plug-Ins/Components/DCC-I.component/Contents/MacOS/DCC-I" \
                "$installed_root/Library/Audio/Plug-Ins/VST3/DCC-I.vst3/Contents/MacOS/DCC-I" \
                "$installed_root/Library/Application Support/Poise Audio/DCC-I/DCCIScanWorker" \
                "$installed_root/Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib"; do
    printf '\nExecutable: %s\n' "$binary"
    if [[ ! -f "$binary" ]]; then echo "Not installed."; continue; fi
    "$tools_dir/file" "$binary" 2>&1 || true
    # lipo/otool require Apple's developer tools. Avoid triggering their
    # installation prompt on a recipient's Mac that has no build tools.
    if [[ -x "$tools_dir/xcode-select" ]] && "$tools_dir/xcode-select" -p >/dev/null 2>&1; then
      "$tools_dir/lipo" -archs "$binary" 2>&1 || true
      "$tools_dir/otool" -l "$binary" 2>&1 | awk '
        /architecture/ { print }
        /cmd LC_BUILD_VERSION|cmd LC_VERSION_MIN_MACOSX/ { remaining=8 }
        remaining>0 { print; remaining-- }
      '
    fi
  done
  printf '\nRecent DCC-I installation errors (up to 320 lines):\n'
  log="$installed_root/var/log/install.log"
  if [[ -r "$log" ]]; then
    tail -n 2000 "$log" | LC_ALL=C grep -Ei -A 5 -B 2 'DCC[-_ ]?I|audio\.poise\.dcci|DCCIScanWorker' | tail -n 320 | cut -c 1-4000 || true
  else
    echo "install.log could not be read. In Installer, open Window > Installer Log and show all logs."
  fi
  printf '\nCollection finished. Existing files, plugins, caches and settings were not changed.\n'
} > "$report" 2>&1
echo "Installation report: $report"
echo "Send Report.txt to Poise Audio, including the most recent failed installation."
if [[ -z "$fixture_root" ]]; then open -t "$report" || true; fi
