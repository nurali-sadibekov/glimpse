#define MyAppVersion "1.0.0"

#define MyAppName "Glimpse"
#define MyAppExe "glimpse.exe"

[Setup]
AppId={{6F0B7A52-3C1D-4E8A-9B54-2D7E1A4C9F10}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
VersionInfoVersion={#MyAppVersion}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=.
OutputBaseFilename=Glimpse_v{#MyAppVersion}_Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\{#MyAppExe}
ChangesEnvironment=yes

[Tasks]
Name: "addtopath"; Description: "Add Glimpse to the PATH (run ""glimpse"" from any console)"; Flags: unchecked

[Files]
Source: "..\glimpse.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\config.ini"; DestDir: "{app}"; Flags: onlyifdoesntexist uninsneveruninstall

[Icons]
Name: "{group}\Glimpse (console)"; Filename: "{cmd}"; Parameters: "/k ""{app}\{#MyAppExe}"""; WorkingDir: "{app}"
Name: "{group}\Edit config.ini"; Filename: "notepad.exe"; Parameters: """{app}\config.ini"""
Name: "{group}\Uninstall Glimpse"; Filename: "{uninstallexe}"

[Registry]
Root: HKCU; Subkey: "Environment"; ValueType: expandsz; ValueName: "Path"; ValueData: "{olddata};{app}"; Tasks: addtopath; Check: NeedsPath(ExpandConstant('{app}'))

[Code]
function NeedsPath(Dir: string): Boolean;
var
  Paths: string;
begin
  if not RegQueryStringValue(HKEY_CURRENT_USER, 'Environment', 'Path', Paths) then
    Paths := '';
  Result := Pos(';' + Lowercase(Dir) + ';', ';' + Lowercase(Paths) + ';') = 0;
end;

function InitializeSetup(): Boolean;
var
  Code: Integer;
begin
  Result := True;
  if not Exec(ExpandConstant('{cmd}'), '/c ffmpeg -version && ffprobe -version', '', SW_HIDE, ewWaitUntilTerminated, Code) or (Code <> 0) then
    MsgBox('FFmpeg (ffmpeg and ffprobe) was not found on PATH.' + #13#10 +
           'Glimpse needs it to work. Install FFmpeg after setup, or Glimpse will report an error when started.',
           mbInformation, MB_OK);
end;
