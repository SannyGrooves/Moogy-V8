; Inno Setup 6 script, run by package.ps1, which supplies every {#...} value.
; WRITTEN, NEVER RUN. Add your license text (LicenseFile=) once one is chosen (D104),
; and give AppId a new GUID of your own before the first release. Never change it after.
[Setup]
AppId={{REPLACE-WITH-YOUR-OWN-GUID}
AppName={#Product}
AppVersion={#Version}
AppPublisher={#Company}
DefaultDirName={autopf}\{#Company}\{#Product}
DefaultGroupName={#Product}
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir={#OutputDir}
OutputBaseFilename={#OutputName}
Compression=lzma2
SolidCompression=yes

[Types]
Name: "full"; Description: "Plug-in and standalone program"
Name: "custom"; Description: "Choose"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plug-in"; Types: full custom
Name: "app"; Description: "Standalone program"; Types: full custom

[Files]
Source: "{#Vst3}\*"; DestDir: "{commoncf64}\VST3\{#Product}.vst3"; Components: vst3; Flags: recursesubdirs ignoreversion
Source: "{#App}"; DestDir: "{app}"; Components: app; Flags: ignoreversion

[Icons]
Name: "{group}\{#Product}"; Filename: "{app}\{#Product}.exe"; Components: app
