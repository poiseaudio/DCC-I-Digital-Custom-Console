#define AppName "DCC-I"
#define AppVersion "2.0.3"
#define BuildRoot AddBackslash(SourcePath) + "build-windows-dcci"

[Setup]
AppId=audio.poise.dcci.windows
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Poise Audio
DefaultDirName={autopf}\Poise Audio\DCC-I
DefaultGroupName=Poise Audio\DCC-I
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir={#SourcePath}
OutputBaseFilename=DCC-I-2.0.3-Windows-x64-Setup
Compression=lzma2
SolidCompression=yes
SetupIconFile={#SourcePath}\Assets\DCC-I.ico
UninstallDisplayIcon={app}\DCC-I.exe

[Registry]
Root: HKLM64; Subkey: "Software\Poise Audio\DCC-I"; ValueType: string; ValueName: "InstallDir"; ValueData: "{app}"; Flags: uninsdeletekey

[UninstallDelete]
Type: filesandordirs; Name: "{userappdata}\Poise Audio\DCC-I"

[Files]
; Keep the whole VST3 bundle, including its Contents/resources and moduleinfo.
Source: "{#BuildRoot}\DCCI_artefacts\Release\VST3\DCC-I.vst3\*"; DestDir: "{commoncf64}\VST3\DCC-I.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#BuildRoot}\DCCI_artefacts\Release\Standalone\DCC-I.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourcePath}\Integration\AbletonLive\DCCI_Link\*.py"; DestDir: "{app}\DCCIBridges\AbletonLive\DCCI_Link"; Flags: ignoreversion
Source: "{#BuildRoot}\DCCIScanWorker_artefacts\Release\DCCIScanWorker.exe"; DestDir: "{app}"; Flags: ignoreversion

Source: "{#BuildRoot}\Release\reaper_dcci.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BuildRoot}\Release\reaper_dcci.dll"; DestDir: "{userappdata}\REAPER\UserPlugins"; Flags: ignoreversion

[Icons]
Name: "{group}\DCC-I"; Filename: "{app}\DCC-I.exe"

[Run]
Filename: "{app}\DCC-I.exe"; Description: "Launch DCC-I and install DAW bridges for this user"; Flags: nowait postinstall skipifsilent runasoriginaluser
