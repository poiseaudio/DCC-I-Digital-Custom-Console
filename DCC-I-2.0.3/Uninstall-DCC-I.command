#!/bin/bash
set -eo pipefail # macOS ships Bash 3.2, whose nounset rejects empty arrays.
shopt -s nullglob

mode=uninstall
include_downloads=0
for option in "$@"; do
  case "$option" in
    --check-running-only) mode=check ;;
    --remove-legacy-binaries-only) mode=migrate ;;
    --include-downloads) include_downloads=1 ;;
    *) echo "Usage: bash Uninstall-DCC-I.command [--include-downloads]"; exit 2 ;;
  esac
done

# Regression tests run against a marked temporary filesystem, never the Mac.
root="${DCCI_UNINSTALL_TEST_ROOT:-}"
if [[ -n "$root" ]]; then
  if [[ "$root" != /* || "$root" == / || ! -f "$root/.dcci-uninstall-fixture" ]]; then
    echo "Invalid uninstall test filesystem."
    exit 2
  fi
  root="${root%/}"
else
  if [[ "$(uname -s)" != Darwin ]]; then echo "This uninstaller is for macOS."; exit 1; fi
  if [[ "$(id -u)" -ne 0 ]]; then
    echo "Administrator access is needed to remove DCC-I for all users."
    exec sudo /bin/bash "$0" "$@"
  fi
fi

homes=()
add_home() {
  local account_home="$1" existing
  [[ "$account_home" == /* && "$account_home" != / && "$account_home" != /var/empty ]] || return 0
  # macOS /var is an alias for /private/var. Normalize this one known home
  # only when both paths identify the same directory; retain all other guards.
  if [[ "$account_home" == "$root/var/root" && -L "$root/var" && "$account_home" -ef "$root/private/var/root" ]]; then
    account_home="$root/private/var/root"
  fi
  for existing in "${homes[@]}"; do [[ "$account_home" == "$existing" ]] && return 0; done
  homes+=("$account_home")
}
for account_home in "$root"/Users/* "$root"/var/root "$root"/private/var/root; do
  [[ -d "$account_home" && ! -L "$account_home" ]] && add_home "$account_home"
done
if [[ -z "$root" && -x /usr/bin/dscl ]]; then
  while IFS= read -r account; do
    case "$account" in _*|daemon|nobody) continue ;; esac
    account_home="$(/usr/bin/dscl . -read "/Users/$account" NFSHomeDirectory 2>/dev/null | sed -n 's/^NFSHomeDirectory: //p' || true)"
    [[ -d "$account_home" && ! -L "$account_home" ]] && add_home "$account_home"
  done < <(/usr/bin/dscl . -list /Users)
fi

binary_paths=()
add_binaries() {
  local base="$1" applications="$2"
  binary_paths+=("$base/Audio/Plug-Ins/VST3/DCC-I.vst3/Contents/MacOS/DCC-I"
                 "$base/Audio/Plug-Ins/Components/DCC-I.component/Contents/MacOS/DCC-I"
                 "$applications/DCC-I.app/Contents/MacOS/DCC-I"
                 "$base/Application Support/Poise Audio/DCC-I/DCCIScanWorker"
                 "$base/Application Support/REAPER/UserPlugins/reaper_dcci.dylib")
}
add_binaries "$root/Library" "$root/Applications"
for account_home in "${homes[@]}"; do add_binaries "$account_home/Library" "$account_home/Applications"; done
if [[ -z "$root" ]]; then
  active="$(/usr/sbin/lsof -t "${binary_paths[@]}" 2>/dev/null || true)"
  if [[ -n "$active" ]] || pgrep -x DCC-I >/dev/null || pgrep -x DCCIScanWorker >/dev/null; then
    echo "Close DCC-I and any DAW using it, then run this command again."
    exit 1
  fi
fi
[[ "$mode" == check ]] && exit 0

failures=0
remove_owned() {
  local path="$1" parent="$1"
  [[ -e "$path" || -L "$path" ]] || return 0
  # Remove a named symlink itself, but never follow a symlink in its parent
  # path. This matters when an administrator cleans other users' profiles.
  while [[ "$parent" != / && "$parent" != "$root" ]]; do
    parent="${parent%/*}"
    [[ -n "$parent" ]] || parent=/
    if [[ -L "$parent" ]]; then
      echo "Skipped symlinked parent: $path"
      failures=$((failures + 1))
      return 0
    fi
  done
  if rm -rf -- "$path"; then echo "Removed: $path"; else failures=$((failures + 1)); fi
}

remove_binaries() {
  local library="$1" applications="$2"
  remove_owned "$library/Audio/Plug-Ins/VST3/DCC-I.vst3"
  remove_owned "$library/Audio/Plug-Ins/Components/DCC-I.component"
  remove_owned "$library/Audio/Plug-Ins/VST/DCCI.vst"
  remove_owned "$applications/DCC-I.app"
  remove_owned "$library/Application Support/Poise Audio/DCC-I/DCCIScanWorker"
  remove_owned "$library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib"
  remove_owned "$library/Application Support/REAPER/Scripts/DCCI-Reaper-Bridge.lua"
  remove_owned "$library/Application Support/REAPER/DCCI-Reaper-Bridge.lua"
}

remove_data() {
  local library="$1" path
  for path in "$library/Application Support/Poise Audio/DCC-I" "$library/DCC-I" \
              "$library/Application Support/Poise Audio/DCC-I.settings" "$library/Preferences/DCC-I.settings" \
              "$library/Caches/DCC-I" "$library/Logs/DCC-I" \
              "$library"/Preferences/audio.poise.dcci.* "$library"/Caches/audio.poise.dcci.* \
              "$library"/Saved\ Application\ State/audio.poise.dcci.* \
              "$library"/Application\ Support/CrashReporter/DCC-I* \
              "$library"/Logs/DiagnosticReports/DCC-I*.crash \
              "$library"/Logs/DiagnosticReports/DCC-I*.ips; do
    remove_owned "$path"
  done
}

if [[ "$mode" == uninstall ]]; then
  remove_binaries "$root/Library" "$root/Applications"
  remove_data "$root/Library"
  remove_owned "$root/Applications/Uninstall DCC-I.command"
  for path in "$root"/private/var/folders/*/*/{C,T}/audio.poise.dcci.* \
              "$root"/private/var/folders/*/*/{C,T}/DCC-I*; do
    remove_owned "$path"
  done
fi
for account_home in "${homes[@]}"; do
  remove_binaries "$account_home/Library" "$account_home/Applications"
  if [[ "$mode" == migrate && -z "$root" ]]; then
    # Earlier account-only packages could leave the cache folder root-owned.
    # Repair only DCCI's directory, without traversing symbolic links.
    data="$account_home/Library/Application Support/Poise Audio/DCC-I"
    if [[ -d "$data" && ! -L "$data" && ! -L "$account_home/Library" && ! -L "$account_home/Library/Application Support" ]]; then
      owner="$(stat -f '%u:%g' "$account_home")"
      chown -R -h "$owner" "$data"
      find "$data" -type d -exec chmod u+rwx {} +
      find "$data" -type f -exec chmod u+rw {} +
    fi
  fi
  if [[ "$mode" == uninstall ]]; then
    remove_data "$account_home/Library"
    remove_owned "$account_home/Applications/Uninstall DCC-I.command"
    if [[ "$include_downloads" -eq 1 ]]; then
      for folder in "$account_home/Downloads" "$account_home/Desktop"; do
        for path in "$folder"/DCC-I-*-SourceKit.zip "$folder"/DCC-I-*-macOS.pkg \
                    "$folder"/Uninstall-DCC-I.command; do remove_owned "$path"; done
        project="$folder/DCC-I-2.0.3"
        if [[ -f "$project/CMakeLists.txt" && ! -L "$project" ]] &&
           grep -Eq '^project\(DCCI VERSION ' "$project/CMakeLists.txt"; then
          remove_owned "$project"
        fi
      done
    fi
  fi
done

if [[ "$mode" == uninstall && -z "$root" ]]; then
  if /usr/sbin/pkgutil --pkg-info audio.poise.dcci >/dev/null 2>&1; then
    /usr/sbin/pkgutil --forget audio.poise.dcci || failures=$((failures + 1))
  fi
fi
if [[ "$failures" -ne 0 ]]; then
  echo "DCC-I cleanup finished with $failures paths that could not be removed."
  exit 1
fi
if [[ "$mode" == migrate ]]; then
  echo "Legacy account-only binaries removed. Scan data was kept."
else
  echo "DCC-I's installed app, plugins, helper, bridge, preferences, cache and logs have been removed for all users."
fi
