#!/bin/bash
set -euo pipefail

cd "$(dirname "$0")"
use_build=0
install_now=0
for option in "$@"; do
  case "$option" in
    --use-build) use_build=1 ;;
    --install) install_now=1 ;;
    *) echo "Usage: bash Create-DCC-I-Installer.command [--use-build] [--install]"; exit 2 ;;
  esac
done

if [[ "$(uname -s)" != "Darwin" ]]; then
  echo "Create this macOS installer on a Mac."
  exit 1
fi
if [[ "$(id -u)" -eq 0 ]]; then
  echo "Run this as your normal Mac user, without sudo."
  exit 1
fi
if ! command -v pkgbuild >/dev/null 2>&1; then
  echo "macOS pkgbuild was not found. Install Apple's command line tools: xcode-select --install"
  exit 1
fi
if [[ ! -x /usr/libexec/PlistBuddy ]]; then
  echo "macOS PlistBuddy was not found; the package cannot be made safely."
  exit 1
fi
# Build and validate first. The .pkg installs the same files for every user.
if [[ "$use_build" -eq 0 ]]; then
  bash ./Build-DCC-I.command --build-only
fi
if ! command -v productbuild >/dev/null 2>&1; then
  echo "macOS productbuild was not found. Install Apple's command line tools."
  exit 1
fi

build_dir="$PWD/build-mac-dcci"
cmake_bin="$(command -v cmake || true)"
if [[ -z "$cmake_bin" && -x /Applications/CMake.app/Contents/bin/cmake ]]; then cmake_bin=/Applications/CMake.app/Contents/bin/cmake; fi
if [[ -z "$cmake_bin" ]]; then echo "CMake is required to verify the current build before packaging."; exit 1; fi
# --use-build must never package old binaries merely because they exist.
"$cmake_bin" "-DDCCI_PROJECT_DIR=$PWD" "-DDCCI_BUILD_DIR=$build_dir" -DDCCI_MODE=check -P Source/VerifyDCCIBuild.cmake
# A current-source receipt alone does not prove that a binary runs on another
# Mac. Check both slices of every installed executable before staging anything.
"$cmake_bin" "-DDCCI_BUILD_DIR=$build_dir" -P Source/VerifyDCCIMacCompatibility.cmake
vst3="$build_dir/DCCI_artefacts/Release/VST3/DCC-I.vst3"
au="$build_dir/DCCI_artefacts/Release/AU/DCC-I.component"
app="$build_dir/DCCI_artefacts/Release/Standalone/DCC-I.app"
worker="$build_dir/DCCIScanWorker_artefacts/Release/DCCIScanWorker"
bridge="$build_dir/DCCIReaperBridge_artefacts/Release/reaper_dcci.dylib"
if [[ ! -x "$worker" ]]; then
  worker="$(find "$build_dir" -type f -name DCCIScanWorker -print -quit)"
fi

# The normal build verifies these outputs. Check again before staging so a
# package never silently contains only some of the requested components.
for bundle in "$vst3" "$au" "$app"; do
  if [[ ! -d "$bundle" ]]; then
    echo "Missing build output: $bundle"
    exit 1
  fi
done
if [[ ! -x "$worker" ]] || ! "$worker" --self-test; then
  echo "The scanner helper was not built or did not pass its self-test."
  exit 1
fi
if [[ ! -f "$bridge" ]] || ! nm -g "$bridge" | grep -F '_ReaperPluginEntry' >/dev/null; then
  echo "The REAPER bridge is missing its entry point. The package was not made."
  exit 1
fi

temp_root="$(mktemp -d "${TMPDIR:-/tmp}/DCCIPkg.XXXXXX")"
trap 'rm -rf "$temp_root"' EXIT
staging="$temp_root/payload"
components="$temp_root/components.plist"
scripts="$temp_root/scripts"
mkdir -p "$staging/Library/Audio/Plug-Ins/VST3" \
         "$staging/Library/Audio/Plug-Ins/Components" \
         "$staging/Applications" \
         "$staging/Library/Application Support/Poise Audio/DCC-I" \
         "$staging/Library/Application Support/REAPER/UserPlugins" \
         "$scripts"
ditto "$vst3" "$staging/Library/Audio/Plug-Ins/VST3/DCC-I.vst3"
ditto "$au" "$staging/Library/Audio/Plug-Ins/Components/DCC-I.component"
ditto "$app" "$staging/Applications/DCC-I.app"
ditto "$worker" "$staging/Library/Application Support/Poise Audio/DCC-I/DCCIScanWorker"
ditto "$bridge" "$staging/Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib"
ditto Uninstall-DCC-I.command "$staging/Applications/Uninstall DCC-I.command"
ditto InstallerScripts/preinstall "$scripts/preinstall"
ditto InstallerScripts/postinstall "$scripts/postinstall"
ditto Uninstall-DCC-I.command "$scripts/Uninstall-DCC-I.command"
find "$staging" -type d -exec chmod 755 {} +
find "$staging" -type f -exec chmod a+r,go-w {} +
chmod 755 "$staging/Library/Application Support/Poise Audio/DCC-I/DCCIScanWorker" \
          "$staging/Applications/Uninstall DCC-I.command" \
          "$staging/Applications/DCC-I.app/Contents/MacOS/DCC-I" \
          "$staging/Library/Audio/Plug-Ins/VST3/DCC-I.vst3/Contents/MacOS/DCC-I" \
          "$staging/Library/Audio/Plug-Ins/Components/DCC-I.component/Contents/MacOS/DCC-I" \
          "$scripts/preinstall" "$scripts/postinstall" "$scripts/Uninstall-DCC-I.command"

# Older macOS Installer versions may search the machine for bundles with the
# same ID and install there instead. Pin each recognized bundle to its path.
pkgbuild --analyze --root "$staging" "$components"
component_index=0
while /usr/libexec/PlistBuddy -c "Print :$component_index" "$components" >/dev/null 2>&1; do
  if /usr/libexec/PlistBuddy -c "Print :$component_index:BundleIsRelocatable" "$components" >/dev/null 2>&1; then
    /usr/libexec/PlistBuddy -c "Set :$component_index:BundleIsRelocatable false" "$components"
  else
    /usr/libexec/PlistBuddy -c "Add :$component_index:BundleIsRelocatable bool false" "$components"
  fi
  component_index=$((component_index + 1))
done
package="$PWD/DCC-I-2.0.3-macOS.pkg"
new_package="$temp_root/DCC-I-2.0.3-macOS.pkg"
component_package="$temp_root/DCCI-components.pkg"
pkgbuild --root "$staging" \
         --component-plist "$components" \
         --scripts "$scripts" \
         --identifier audio.poise.dcci \
         --version 2.0.3 \
         --install-location / \
         --ownership recommended \
         "$component_package"
# Prevent account-only destinations and installation to a different volume.
distribution="$temp_root/Distribution.xml"
cat > "$distribution" <<'XML'
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>DCC-I 2.0.3 / Poise Audio</title>
  <options customize="never" require-scripts="false" rootVolumeOnly="true"/>
  <domains enable_localSystem="true" enable_currentUserHome="false" enable_anywhere="false"/>
  <volume-check script="true">
    <allowed-os-versions><os-version min="10.12"/></allowed-os-versions>
  </volume-check>
  <choices-outline><line choice="dcci"/></choices-outline>
  <choice id="dcci" visible="false"><pkg-ref id="audio.poise.dcci"/></choice>
  <pkg-ref id="audio.poise.dcci" version="2.0.3" auth="Root">DCCI-components.pkg</pkg-ref>
</installer-gui-script>
XML
productbuild --distribution "$distribution" --package-path "$temp_root" "$new_package"
mv -f "$new_package" "$package"

echo "Installer created: $package"
echo "Universal binaries: Intel macOS Sierra 10.12+; Apple silicon macOS Big Sur 11.0+."
echo "Installs for all users: /Applications and /Library/Audio/Plug-Ins."
echo "Uninstaller: /Applications/Uninstall DCC-I.command"
echo "Quit your DAW and DCCI before installing."
if [[ "$install_now" -eq 1 ]]; then
  # Report an open DAW before Installer replaces any files and hides the
  # preinstall message behind a generic package-script failure.
  sudo /bin/bash ./Uninstall-DCC-I.command --check-running-only
  if ! sudo /usr/sbin/installer -pkg "$package" -target /; then
    echo "DCC-I installation failed. Recent installer diagnostics:"
    sudo /usr/bin/tail -n 160 /var/log/install.log |
      /usr/bin/grep -Ei 'DCC-I|DCCI|audio\.poise\.dcci|preinstall|postinstall|script.*(fail|exit)' || true
    echo "For a report to send to Poise Audio, run Diagnose-DCC-I-Install.command on the Mac where installation failed."
    exit 1
  fi
else
  open "$package"
fi
