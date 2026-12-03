#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif

[Setup]
AppId={{B69A9C88-3B13-43C7-AFEA-9B83D1F13E27}
AppName=LCEReborn Live
AppVersion={#AppVersion}
AppPublisher=LCEReborn Live
AppPublisherURL=https://github.com/LCEReborn-Live/LCEReborn
DefaultDirName={localappdata}\Programs\LCEReborn Live
DefaultGroupName=LCEReborn Live
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir=..\build\release
OutputBaseFilename=LCEReborn-Live-Installer-{#AppVersion}
SetupIconFile=..\resources\launcher\icon.ico
LicenseFile=..\LICENSE
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
Compression=lzma2/fast
SolidCompression=yes
#if Ver >= EncodeVer(6,6,0)
WizardStyle=modern dynamic
#else
WizardStyle=modern
#endif
DisableWelcomePage=no
#if Ver >= EncodeVer(6,5,2)
; Mount Rainier from the North, NPS/C. Meleedy. Public domain.
; https://npgallery.nps.gov/AssetDetail/a43ca0e1-9a02-4c05-85b9-e877c1afcca8
WizardImageFile=..\resources\launcher\setup-side.png
WizardSmallImageFile=..\resources\launcher\icon.png
#endif
UninstallDisplayIcon={app}\LCERebornLauncher.exe

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional shortcuts:"

[Files]
Source: "..\build\installer-files\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\LCEReborn Live"; Filename: "{app}\LCERebornLauncher.exe"
Name: "{autodesktop}\LCEReborn Live"; Filename: "{app}\LCERebornLauncher.exe"; Tasks: desktopicon

[InstallDelete]
Type: files; Name: "{app}\packs\1.14 Texture Pack\TexturePack.pck"
Type: files; Name: "{app}\packs\1.14 Texture Pack\Data\x16Data.pck"

[Run]
Filename: "{app}\LCERebornLauncher.exe"; Description: "Launch LCEReborn Live"; Flags: postinstall nowait skipifsilent

[Registry]
Root: HKCU; Subkey: "Software\Classes\lcereborn"; ValueType: string; ValueName: ""; ValueData: "URL:LCEReborn Live"
Root: HKCU; Subkey: "Software\Classes\lcereborn"; ValueType: string; ValueName: "URL Protocol"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\lcereborn\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: """{app}\LCERebornLauncher.exe"",0"
Root: HKCU; Subkey: "Software\Classes\lcereborn\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\LCERebornLauncher.exe"" --live-join ""%1"""

[Code]
procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
    if FileExists(ExpandConstant('{app}\lce-install.json')) then
      DeleteFile(ExpandConstant('{app}\.lce-update.json'));
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  CurrentCommand: String;
begin
  if CurUninstallStep = usPostUninstall then
    if RegQueryStringValue(HKCU, 'Software\Classes\lcereborn\shell\open\command', '', CurrentCommand) then
      if CompareText(CurrentCommand, ExpandConstant('"{app}\LCERebornLauncher.exe" --live-join "%1"')) = 0 then
        RegDeleteKeyIncludingSubkeys(HKCU, 'Software\Classes\lcereborn');
end;
