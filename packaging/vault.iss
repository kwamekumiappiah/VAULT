; VAULT's installer and uninstaller (I1), for Inno Setup 6.
; Made by packaging\package.ps1, which passes AppVersion, SourceDir (the gathered program),
; OutputDir and IconFile.
;
; - Installs for this Windows account only, no administrator needed:
;   %LOCALAPPDATA%\Programs\VAULT. A Start menu shortcut; a desktop one if ticked.
; - Never touches the vault itself (%LOCALAPPDATA%\VAULT): installing again, or a newer
;   version, finds it, and VAULT opens it with the master password.
; - VAULT must be closed first (the mark src/ui/single_instance.h holds: AppMutex).
; - Uninstalling removes the program, its shortcuts and the Start with Windows entry, then
;   asks whether to delete the vault too: No (keep it) is the default.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\build\package\VAULT"
#endif
#ifndef OutputDir
  #define OutputDir "..\build\installer"
#endif
#ifndef IconFile
  #define IconFile "..\resources\vault.ico"
#endif

[Setup]
; The same AppId in every version, so a newer VAULT updates this one (never change it).
AppId={{6F3C2B9E-4A1D-4C7B-9E25-8B1D0C7A5F41}
AppName=VAULT
AppVersion={#AppVersion}
AppVerName=VAULT {#AppVersion}
AppPublisher=VAULT
VersionInfoVersion={#AppVersion}
VersionInfoDescription=VAULT password manager setup
PrivilegesRequired=lowest
DefaultDirName={autopf}\VAULT
DisableProgramGroupPage=yes
DefaultGroupName=VAULT
UninstallDisplayName=VAULT
UninstallDisplayIcon={app}\vault.exe
SetupIconFile={#IconFile}
; Keep the same name as single_instance.h's kRunningMutex.
AppMutex=VAULT.PasswordManager.Running
OutputDir={#OutputDir}
OutputBaseFilename=VAULT-Setup-{#AppVersion}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Shortcuts:"; Flags: unchecked

[InstallDelete]
; An update replaces the whole program: no DLL or plugin of an older version is left behind.
Type: files; Name: "{app}\*.dll"
Type: filesandordirs; Name: "{app}\generic"
Type: filesandordirs; Name: "{app}\iconengines"
Type: filesandordirs; Name: "{app}\imageformats"
Type: filesandordirs; Name: "{app}\networkinformation"
Type: filesandordirs; Name: "{app}\platforms"
Type: filesandordirs; Name: "{app}\styles"
Type: filesandordirs; Name: "{app}\tls"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\VAULT"; Filename: "{app}\vault.exe"; Comment: "VAULT password manager"
Name: "{autodesktop}\VAULT"; Filename: "{app}\vault.exe"; Comment: "VAULT password manager"; Tasks: desktopicon

[Run]
Filename: "{app}\vault.exe"; Description: "Open VAULT"; Flags: nowait postinstall skipifsilent

[Code]
const
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  DataDir: String;
begin
  if CurUninstallStep = usUninstall then
  begin
    { Start with Windows would point at a program that is gone. }
    RegDeleteValue(HKEY_CURRENT_USER, RunKey, 'VAULT');
  end;
  if CurUninstallStep = usPostUninstall then
  begin
    DataDir := ExpandConstant('{localappdata}\VAULT');
    if UninstallSilent or not DirExists(DataDir) then
      Exit;
    { No (keep it) is the default: Enter keeps the vault. }
    if MsgBox('VAULT has been removed.' + #13#10#13#10 +
              'Also delete your vault and settings?' + #13#10#13#10 +
              'Your vault holds every password you saved in VAULT. Choose No to keep it: ' +
              'if you install VAULT again, it opens with your master password.',
              mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
    begin
      if MsgBox('Delete your vault for good?' + #13#10#13#10 +
                'Every saved password is gone unless you have a backup. This can''t be undone.' + #13#10#13#10 +
                'Backups and exported CSV files you saved elsewhere are not deleted: ' +
                'remove exported CSV files yourself, as they hold passwords unencrypted.',
                mbError, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      begin
        if not DelTree(DataDir, True, True, True) then
          MsgBox('Some files could not be deleted. Remove this folder yourself:' + #13#10 + DataDir,
                 mbInformation, MB_OK);
      end;
    end;
  end;
end;
