; Tesseract Equalizer - Windows installer (Inno Setup 6)
; Tesseract Studio / Emerson de Souza Gonçalves - https://portifolio-henna-omega.vercel.app/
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
; Same AppId as the versions named "EqualizerX": installing upgrades them in place.
AppId={{8C3A6F2E-5B1D-4E7A-9C2F-3D4E5F6A7B8C}
AppName=Tesseract Equalizer
AppVersion={#AppVersion}
AppVerName=Tesseract Equalizer {#AppVersion}
AppPublisher=Tesseract Studio
AppPublisherURL=https://portifolio-henna-omega.vercel.app/
AppSupportURL=https://portifolio-henna-omega.vercel.app/
AppCopyright=(C) Tesseract Studio / Emerson de Souza Gonçalves
AppComments=Desenvolvido por Tesseract Studio / Emerson de Souza Gonçalves
VersionInfoVersion={#AppVersion}
VersionInfoCompany=Tesseract Studio
VersionInfoProductName=Tesseract Equalizer
VersionInfoDescription=Instalador do Tesseract Equalizer
VersionInfoCopyright=(C) Tesseract Studio / Emerson de Souza Gonçalves
; Pasta própria: "{autopf}\Tesseract Studio" é a pasta do launcher Tesseract Studio, que o
; instalador dele apaga inteira ao atualizar ou desinstalar.
DefaultDirName={autopf}\Tesseract Equalizer
DefaultGroupName=Tesseract Equalizer
DisableProgramGroupPage=yes
; Per-user install by default (no administrator needed); the user may choose all users.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir={#OutputDir}
OutputBaseFilename=TesseractEqualizer-{#AppVersion}-windows-x64-setup
#ifdef IconFile
SetupIconFile={#IconFile}
#endif
UninstallDisplayIcon={app}\bin\TesseractEqualizer.exe
UninstallDisplayName=Tesseract Equalizer
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
; Close a running Tesseract Equalizer / service before replacing files (Restart Manager).
CloseApplications=force
RestartApplications=no

[Languages]
Name: "ptbr"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
ptbr.AutoStart=Iniciar o Tesseract Equalizer com o Windows (na bandeja do sistema)
en.AutoStart=Start Tesseract Equalizer with Windows (in the system tray)
ptbr.Background=Segundo plano:
en.Background=Background:

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "autostart"; Description: "{cm:AutoStart}"; GroupDescription: "{cm:Background}"

[InstallDelete]
; Files of the versions named "EqualizerX" (upgrade in place).
Type: files; Name: "{app}\bin\EqualizerX.exe"
Type: files; Name: "{app}\bin\EqualizerXService.exe"
Type: files; Name: "{app}\bin\EqualizerXPluginHost.exe"
Type: files; Name: "{autoprograms}\EqualizerX.lnk"
Type: files; Name: "{autodesktop}\EqualizerX.lnk"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Tesseract Equalizer"; Filename: "{app}\bin\TesseractEqualizer.exe"; Comment: "Equalizador e roteador de áudio - Tesseract Studio / Emerson de Souza Gonçalves"
Name: "{autodesktop}\Tesseract Equalizer"; Filename: "{app}\bin\TesseractEqualizer.exe"; Tasks: desktopicon

[Registry]
; HKA = HKLM for an all-users install, HKCU for a per-user install.
; The old "EqualizerX" autostart entry is removed; the new one is added if chosen.
Root: HKA; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "EqualizerX"; Flags: deletevalue
Root: HKA; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "Tesseract Equalizer"; \
    ValueData: """{app}\bin\TesseractEqualizer.exe"" --background"; Flags: uninsdeletevalue; Tasks: autostart

[Run]
Filename: "{app}\bin\TesseractEqualizer.exe"; Description: "{cm:LaunchProgram,Tesseract Equalizer}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
; Stop the audio service and the tray app before files are removed.
Filename: "{app}\bin\eqxctl.exe"; Parameters: "--no-start shutdown"; Flags: runhidden waituntilterminated; RunOnceId: "StopService"
Filename: "{sys}\taskkill.exe"; Parameters: "/IM TesseractEqualizer.exe /F"; Flags: runhidden waituntilterminated; RunOnceId: "StopUi"
Filename: "{sys}\taskkill.exe"; Parameters: "/IM TesseractEqualizerPluginHost.exe /F"; Flags: runhidden waituntilterminated; RunOnceId: "StopPluginHosts"

[Code]
// Upgrades: ask a running service to stop cleanly, and close an old "EqualizerX"
// window, before files are replaced.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ResultCode: Integer;
  Ctl: String;
begin
  Ctl := ExpandConstant('{app}\bin\eqxctl.exe');
  if FileExists(Ctl) then
    Exec(Ctl, '--no-start shutdown', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/IM EqualizerX.exe /F', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/IM TesseractEqualizer.exe /F', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Result := '';
end;
