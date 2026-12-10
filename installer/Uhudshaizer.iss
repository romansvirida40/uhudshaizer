; Inno Setup script: Windows installer for Uhudshaizer Pro (VST3)
; Build: iscc /DSourceDir="<path to folder containing 'Uhudshaizer Pro.vst3'>" Uhudshaizer.iss

#ifndef SourceDir
  #define SourceDir "..\build\Uhudshaizer_artefacts\Release\VST3"
#endif

[Setup]
AppId={{6E1C2B57-91D4-4C61-9B7B-5A1C7D0E2F11}
AppName=Uhudshaizer Pro
AppVersion=1.3.0
AppPublisher=Uhudshaizer Audio
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputBaseFilename=Uhudshaizer-Pro-Setup
OutputDir=Output
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=Uhudshaizer Pro (VST3)

[Languages]
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Files]
Source: "{#SourceDir}\Uhudshaizer Pro.vst3\*"; DestDir: "{commoncf64}\VST3\Uhudshaizer Pro.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs

[Messages]
russian.FinishedLabel=Uhudshaizer Pro установлен в C:\Program Files\Common Files\VST3.%n%nВ FL Studio: Options → Manage plugins → Find installed plugins.
