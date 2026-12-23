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
; L3: in Windows' display language when the installer has it; asks only otherwise.
ShowLanguageDialog=auto

[Languages]
; The same languages as VAULT itself (L3). This file is UTF-8 with a byte order mark, which
; Inno Setup needs for the accented letters below.
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "french"; MessagesFile: "compiler:Languages\French.isl"
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "german"; MessagesFile: "compiler:Languages\German.isl"
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[CustomMessages]
; VAULT's own words in the installer and uninstaller (%n is a new line, %1 a folder).
english.ShortcutComment=VAULT password manager
english.DeleteVaultAsk=VAULT has been removed.%n%nAlso delete your vault and settings?%n%nYour vault holds every password you saved in VAULT. Choose No to keep it: if you install VAULT again, it opens with your master password.
english.DeleteVaultConfirm=Delete your vault for good?%n%nEvery saved password is gone unless you have a backup. This can't be undone.%n%nBackups and exported CSV files you saved elsewhere are not deleted: remove exported CSV files yourself, as they hold passwords unencrypted.
english.DeleteVaultFailed=Some files could not be deleted. Remove this folder yourself:%n%1
french.ShortcutComment=Gestionnaire de mots de passe VAULT
french.DeleteVaultAsk=VAULT a été désinstallé.%n%nSupprimer aussi votre coffre et vos paramètres ?%n%nVotre coffre contient tous les mots de passe enregistrés dans VAULT. Choisissez Non pour le garder : si vous réinstallez VAULT, il s'ouvrira avec votre mot de passe principal.
french.DeleteVaultConfirm=Supprimer définitivement votre coffre ?%n%nTous les mots de passe enregistrés seront perdus, sauf si vous avez une sauvegarde. Cette action est irréversible.%n%nLes sauvegardes et les fichiers CSV exportés ailleurs ne sont pas supprimés : supprimez vous-même les fichiers CSV exportés, car ils contiennent des mots de passe en clair.
french.DeleteVaultFailed=Certains fichiers n'ont pas pu être supprimés. Supprimez vous-même ce dossier :%n%1
spanish.ShortcutComment=Gestor de contraseñas VAULT
spanish.DeleteVaultAsk=VAULT se ha desinstalado.%n%n¿Eliminar también tu bóveda y tus ajustes?%n%nTu bóveda contiene todas las contraseñas que guardaste en VAULT. Elige No para conservarla: si vuelves a instalar VAULT, se abrirá con tu contraseña maestra.
spanish.DeleteVaultConfirm=¿Eliminar tu bóveda para siempre?%n%nSe perderán todas las contraseñas guardadas, salvo que tengas una copia de seguridad. No se puede deshacer.%n%nLas copias de seguridad y los archivos CSV exportados que guardaste en otro lugar no se eliminan: elimina tú mismo los CSV exportados, porque contienen contraseñas sin cifrar.
spanish.DeleteVaultFailed=Algunos archivos no se pudieron eliminar. Elimina tú mismo esta carpeta:%n%1
german.ShortcutComment=VAULT Passwort-Manager
german.DeleteVaultAsk=VAULT wurde entfernt.%n%nAuch Ihren Tresor und Ihre Einstellungen löschen?%n%nIhr Tresor enthält jedes Passwort, das Sie in VAULT gespeichert haben. Wählen Sie Nein, um ihn zu behalten: Wenn Sie VAULT erneut installieren, öffnet er sich mit Ihrem Master-Passwort.
german.DeleteVaultConfirm=Ihren Tresor endgültig löschen?%n%nJedes gespeicherte Passwort ist weg, sofern Sie keine Sicherung haben. Das kann nicht rückgängig gemacht werden.%n%nSicherungen und exportierte CSV-Dateien, die Sie anderswo gespeichert haben, werden nicht gelöscht: Löschen Sie exportierte CSV-Dateien selbst, da sie Passwörter unverschlüsselt enthalten.
german.DeleteVaultFailed=Einige Dateien konnten nicht gelöscht werden. Löschen Sie diesen Ordner selbst:%n%1
brazilianportuguese.ShortcutComment=Gerenciador de senhas VAULT
brazilianportuguese.DeleteVaultAsk=O VAULT foi removido.%n%nExcluir também seu cofre e suas configurações?%n%nSeu cofre contém todas as senhas que você salvou no VAULT. Escolha Não para mantê-lo: se você instalar o VAULT de novo, ele abre com sua senha mestra.
brazilianportuguese.DeleteVaultConfirm=Excluir seu cofre de vez?%n%nTodas as senhas salvas serão perdidas, a menos que você tenha um backup. Não é possível desfazer.%n%nBackups e arquivos CSV exportados que você salvou em outro lugar não são excluídos: exclua você mesmo os CSV exportados, pois eles contêm senhas sem criptografia.
brazilianportuguese.DeleteVaultFailed=Alguns arquivos não puderam ser excluídos. Exclua você mesmo esta pasta:%n%1

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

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
Type: filesandordirs; Name: "{app}\translations"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\VAULT"; Filename: "{app}\vault.exe"; Comment: "{cm:ShortcutComment}"
Name: "{autodesktop}\VAULT"; Filename: "{app}\vault.exe"; Comment: "{cm:ShortcutComment}"; Tasks: desktopicon

[Run]
Filename: "{app}\vault.exe"; Description: "{cm:LaunchProgram,VAULT}"; Flags: nowait postinstall skipifsilent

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
    { In the uninstaller's language ([CustomMessages]). }
    if MsgBox(CustomMessage('DeleteVaultAsk'), mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
    begin
      if MsgBox(CustomMessage('DeleteVaultConfirm'), mbError, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      begin
        if not DelTree(DataDir, True, True, True) then
          MsgBox(FmtMessage(CustomMessage('DeleteVaultFailed'), [DataDir]), mbInformation, MB_OK);
      end;
    end;
  end;
end;
