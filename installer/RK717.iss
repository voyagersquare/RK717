; RK-717 - Windows instaler (Inno Setup 6)
; CI:  iscc /DAppVersion=2.0.0 installer\RK717.iss

#ifndef AppVersion
  #define AppVersion "5.1.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\build\RK717_artefacts\Release"
#endif

[Setup]
AppId={{8E2B7C41-3D5A-4F17-9B6E-717A2C5D0E31}
AppName=RK-717 Sampler
AppVersion={#AppVersion}
AppVerName=RK-717 Sampler {#AppVersion}
AppPublisher=RK717
DefaultDirName={autopf}\RK-717
DefaultGroupName=RK-717
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\RK-717.exe
UninstallDisplayName=RK-717 Sampler
SetupIconFile=..\Resources\RK717.ico
OutputDir=..\build\installer
OutputBaseFilename=RK-717-Setup-{#AppVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequiredOverridesAllowed=dialog
CloseApplications=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#SourceDir}\RK-717.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\Resources\LiberationSans-OFL.txt"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "..\Resources\TEXTURES.txt"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}\licenses"; DestName: "RK-717-LICENSE.txt"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\RK-717 Sampler"; Filename: "{app}\RK-717.exe"
Name: "{autoprograms}\{cm:UninstallProgram,RK-717 Sampler}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\RK-717 Sampler"; Filename: "{app}\RK-717.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\RK-717.exe"; Description: "{cm:LaunchProgram,RK-717 Sampler}"; Flags: nowait postinstall skipifsilent
