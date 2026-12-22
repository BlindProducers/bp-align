[Setup]
AppId=com.blindproducers.bpalign
AppName=BP Align
AppVersion={#AppVersion}
VersionInfoVersion={#AppVersion}
AppPublisher=Blind Producers
AppPublisherURL=https://github.com/BlindProducers/bp-align
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17134
PrivilegesRequired=lowest
DefaultDirName={usercf}\VST3
AppendDefaultDirName=no
DirExistsWarning=no
DisableDirPage=yes
DisableProgramGroupPage=yes
UninstallFilesDir={localappdata}\Blind Producers\BP Align\Uninstall
OutputDir=..\dist
OutputBaseFilename=BP-Align-Windows-x64
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Files]
Source: "..\build\BPAlign_artefacts\Release\VST3\BP Align.vst3\*"; DestDir: "{app}\BP Align.vst3"; Flags: ignoreversion recursesubdirs
Source: "..\README.md"; DestDir: "{app}"; DestName: "BP Align README.md"; Flags: ignoreversion
Source: "..\third_party\nvda_controller\LICENSE"; DestDir: "{app}\BP Align.vst3\Contents\Resources"; DestName: "NVDA-LICENSE.txt"; Flags: ignoreversion
