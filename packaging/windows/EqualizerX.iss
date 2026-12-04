; EqualizerX - Windows installer (Inno Setup 6)
; Built by packaging/windows/build-installer.ps1, which passes:
;   /DAppVersion=x.y.z /DSourceDir=<install tree> /DOutputDir=<dist> /DIconFile=<.ico>

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #error SourceDir is required
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif

[Setup]
AppId={{8C3A6F2E-5B1D-4E7A-9C2F-3D4E5F6A7B8C}
AppName=EqualizerX
AppVersion={#AppVersion}
AppVerName=EqualizerX {#AppVersion}
AppPublisher=Tesseract Studio
AppCopyright=(C) Tesseract Studio
VersionInfoVersion={#AppVersion}
VersionInfoCompany=Tesseract Studio
VersionInfoDescription=Instalador do EqualizerX
DefaultDirName={autopf}\Tesseract Studio\EqualizerX
DefaultGroupName=EqualizerX
DisableProgramGroupPage=yes
; Per-user install by default (no administrator needed); the user may choose all users.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir={#OutputDir}
OutputBaseFilename=EqualizerX-{#AppVersion}-windows-x64-setup
#ifdef IconFile
SetupIconFile={#IconFile}
#endif
UninstallDisplayIcon={app}\bin\EqualizerX.exe
UninstallDisplayName=EqualizerX
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
; Close a running EqualizerX / service before replacing files (Restart Manager).
CloseApplications=force
RestartApplications=no

[Languages]
Name: "ptbr"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
ptbr.AutoStart=Iniciar o EqualizerX com o Windows (na bandeja do sistema)
en.AutoStart=Start EqualizerX with Windows (in the system tray)
ptbr.Background=Segundo plano:
en.Background=Background:

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "autostart"; Description: "{cm:AutoStart}"; GroupDescription: "{cm:Background}"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\EqualizerX"; Filename: "{app}\bin\EqualizerX.exe"; Comment: "Equalizador e roteador de áudio"
Name: "{autodesktop}\EqualizerX"; Filename: "{app}\bin\EqualizerX.exe"; Tasks: desktopicon

[Registry]
; HKA = HKLM for an all-users install, HKCU for a per-user install.
Root: HKA; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "EqualizerX"; \
    ValueData: """{app}\bin\EqualizerX.exe"" --background"; Flags: uninsdeletevalue; Tasks: autostart

[Run]
Filename: "{app}\bin\EqualizerX.exe"; Description: "{cm:LaunchProgram,EqualizerX}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
; Stop the audio service and the tray app before files are removed.
Filename: "{app}\bin\eqxctl.exe"; Parameters: "--no-start shutdown"; Flags: runhidden waituntilterminated; RunOnceId: "StopService"
Filename: "{sys}\taskkill.exe"; Parameters: "/IM EqualizerX.exe /F"; Flags: runhidden waituntilterminated; RunOnceId: "StopUi"
Filename: "{sys}\taskkill.exe"; Parameters: "/IM EqualizerXPluginHost.exe /F"; Flags: runhidden waituntilterminated; RunOnceId: "StopPluginHosts"

[Code]
// Upgrades: ask a running service to stop cleanly before files are replaced.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ResultCode: Integer;
  Ctl: String;
begin
  Ctl := ExpandConstant('{app}\bin\eqxctl.exe');
  if FileExists(Ctl) then
    Exec(Ctl, '--no-start shutdown', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Result := '';
end;
