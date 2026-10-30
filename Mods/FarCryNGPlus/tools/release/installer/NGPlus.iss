; FarCryNGPlus installer (Inno Setup 6.7), drawn as the mod's PDA. package_release.py
; builds it after the zip:
;   python make_installer_art.py <art>          (page pictures, layout.iss, tips.iss)
;   ISCC /DAppVersion=x.y.z /DStageDir=<the zip, unpacked> /DArtDir=<art>
;        /DPayloadBytes=<n> [/DReleaseStage=alpha] /DOutputDir=dist NGPlus.iss
; The stage is the release zip unpacked, laid out as the Far Cry root folder,
; so the installer ships exactly what the zip ships.
;
; Look: every page's background is a picture from make_installer_art.py -- the
; PDA device frame, the five step tabs with the page's tab lit, panel outlines,
; button and checkbox boxes. The stock wizard pages are hidden; the script puts
; its own labels on the boxes (positions from layout.iss), moves the few stock
; controls it keeps (licence text, folder field) into them, and keeps the stock
; buttons off screen: the drawn buttons post BM_CLICK to them, so Enter, Esc and
; Inno's own page logic work unchanged.
;
; Smart part: the welcome page lists what Setup found (the Far Cry folder in an
; earlier NGPlus install, Steam libraries, GOG or the Windows uninstall list,
; its version from Bin32\CrySystem.dll, an installed NGPlus and its version,
; the saves, the free space). When NGPlus is already there the update goes in
; two clicks (licence and folder pages skipped). The folder page checks the
; folder live as it is typed. Setup refuses a folder without Bin32\FarCry.exe,
; with a Far Cry older than 1.4, an NGPlus development checkout (.git), too
; little space, or while the game runs. The install page shows the game's
; loading screen tips; the last page starts the game and opens the guide.
;
; Test hook: Setup.exe /DETECTONLY=1 /LOG=<file> writes the folder it found to
; the log and exits without showing anything.
;
; This file is UTF-8 with a BOM (Inno Setup reads a file without one as ANSI).

#ifndef AppVersion
  #error AppVersion is not defined: package_release.py passes /DAppVersion=x.y.z
#endif
#ifndef StageDir
  #error StageDir is not defined: package_release.py passes /DStageDir=<dir>
#endif
#ifndef ArtDir
  #error ArtDir is not defined: package_release.py passes /DArtDir=<dir>
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif
#ifndef PayloadBytes
  #define PayloadBytes "0"
#endif
#ifndef ReleaseStage
  #define ReleaseStage ""
#endif

#include AddBackslash(ArtDir) + "layout.iss"

[Setup]
AppId={{6E0F3A52-7C1B-4D7A-9B0E-2F4C9A1D5E83}
AppName=Far Cry NGPlus
AppVersion={#AppVersion}
AppVerName=Far Cry NGPlus {#AppVersion}
AppPublisher=UnReiner
VersionInfoVersion={#AppVersion}
DefaultDirName={code:DefaultFarCryDir}
AppendDefaultDirName=no
DirExistsWarning=no
UsePreviousAppDir=yes
DisableWelcomePage=no
DisableDirPage=no
DisableProgramGroupPage=yes
DisableReadyPage=yes
ShowLanguageDialog=auto
DefaultGroupName=Far Cry NGPlus
UninstallFilesDir={app}\Mods\FarCryNGPlus\Uninstall
UninstallDisplayName=Far Cry NGPlus {#AppVersion}
UninstallDisplayIcon={app}\Bin32\FarCry.exe
LicenseFile={#StageDir}\EULA_CryENGINE_MOD_SDK.txt
SetupIconFile={#ArtDir}\NGPlus.ico
; Steam's default library is under Program Files. /CURRENTUSER installs
; without elevation into a folder the user can write (tests use it).
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=commandline
; Setup checks for a running game itself (the Restart Manager page would be
; hidden behind the PDA pages).
CloseApplications=no
; Always write %TEMP%\Setup Log <date> #<n>.txt: players can attach it.
SetupLogging=yes
WizardStyle=modern dark hidebevels
WizardSizePercent=150
WizardBackImageFile={#ArtDir}\page_welcome_0.png,{#ArtDir}\page_welcome_1.png,{#ArtDir}\page_welcome_2.png
Compression=lzma2/max
SolidCompression=yes
OutputDir={#OutputDir}
OutputBaseFilename=FarCryNGPlus-{#AppVersion}-Setup

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"

[CustomMessages]
en.StepWelcome=Welcome
ru.StepWelcome=Привет
en.StepLicense=Licence
ru.StepLicense=Лицензия
en.StepFolder=Game folder
ru.StepFolder=Папка игры
en.StepInstall=Install
ru.StepInstall=Установка
en.StepDone=Done
ru.StepDone=Готово
en.BtnNext=Next
ru.BtnNext=Далее
en.BtnBack=Back
ru.BtnBack=Назад
en.BtnCancel=Cancel
ru.BtnCancel=Отмена
en.BtnInstall=Install
ru.BtnInstall=Установить
en.BtnUpdate=Update
ru.BtnUpdate=Обновить
en.BtnPlay=Play
ru.BtnPlay=Играть
en.BtnClose=Close
ru.BtnClose=Закрыть
en.BtnBrowse=Browse…
ru.BtnBrowse=Обзор…
en.VersionLine=version %1
ru.VersionLine=версия %1
en.StageAlpha=alpha
ru.StageAlpha=альфа
en.TitleFound=FOUND ON THIS PC
ru.TitleFound=НАЙДЕНО НА ЭТОМ КОМПЬЮТЕРЕ
en.TitleLicense=CRYENGINE MOD SDK LICENCE
ru.TitleLicense=ЛИЦЕНЗИЯ CRYENGINE MOD SDK
en.TitleFolder=FAR CRY FOLDER
ru.TitleFolder=ПАПКА FAR CRY
en.TitleCheck=CHECK
ru.TitleCheck=ПРОВЕРКА
en.TitleInstall=INSTALLING
ru.TitleInstall=УСТАНОВКА
en.TitleTip=TIP
ru.TitleTip=СОВЕТ
en.TitleDone=DONE
ru.TitleDone=ГОТОВО
en.LicenseAccept=I accept the agreement
ru.LicenseAccept=Я принимаю условия соглашения
en.DesktopIcon=Desktop shortcut
ru.DesktopIcon=Ярлык на рабочем столе
en.PlayNow=Start Far Cry NGPlus
ru.PlayNow=Запустить Far Cry NGPlus
en.OpenGuide=Open the player guide
ru.OpenGuide=Открыть руководство игрока
en.SrcSteam=Steam
ru.SrcSteam=Steam
en.SrcGog=GOG
ru.SrcGog=GOG
en.SrcUbisoft=Ubisoft Connect
ru.SrcUbisoft=Ubisoft Connect
en.SrcList=installed copy
ru.SrcList=установленная копия
en.SrcPrev=where NGPlus was installed
ru.SrcPrev=там, где уже стоял NGPlus
en.SrcManual=the folder you chose
ru.SrcManual=выбранная вами папка
en.GameFound=Far Cry %1 — %2
ru.GameFound=Far Cry %1 — %2
en.GameNotFound=Far Cry not found
ru.GameNotFound=Far Cry не найден
en.GameNotFoundSub=Choose its folder on the Game folder step.
ru.GameNotFoundSub=Укажите её папку на шаге «Папка игры».
en.ExeOk=Bin32\FarCry.exe is here, Far Cry %1
ru.ExeOk=Bin32\FarCry.exe на месте, Far Cry %1
en.NoExe=No Bin32\FarCry.exe here: choose the folder that holds Bin32
ru.NoExe=Здесь нет Bin32\FarCry.exe: выберите папку, где лежит Bin32
en.OldGame=Far Cry %1: NGPlus needs patch 1.4
ru.OldGame=Far Cry %1: для NGPlus нужен патч 1.4
en.WidescreenFix=Widescreen Fix is installed: remove it to play NGPlus, which has its own wide screen support
ru.WidescreenFix=Установлен Widescreen Fix: удалите его, чтобы играть в NGPlus, — у мода своя поддержка широких экранов
en.DevFolder=An NGPlus development checkout (.git): Setup does not write here
ru.DevFolder=Рабочая копия разработчика NGPlus (.git): сюда установщик не пишет
en.NgpUpdate=NGPlus %1 is installed: it will be updated to %2
ru.NgpUpdate=Стоит NGPlus %1: обновится до %2
en.NgpSame=NGPlus %1 is installed: it will be installed again
ru.NgpSame=Стоит NGPlus %1: установится заново
en.NgpNew=NGPlus goes into Mods\FarCryNGPlus
ru.NgpNew=NGPlus встанет в Mods\FarCryNGPlus
en.SavesKept=Saves, profiles and settings stay
ru.SavesKept=Сохранения, профили и настройки останутся
en.SavesCount=NGPlus saves: %1
ru.SavesCount=Сохранений NGPlus: %1
en.SpaceOk=Needs %1, free on %2 %3
ru.SpaceOk=Нужно %1, на диске %2 свободно %3
en.SpaceLow=Not enough space: needs %1, free on %2 %3
ru.SpaceLow=Мало места: нужно %1, на диске %2 свободно %3
en.GameRunning=Far Cry is running: close the game first
ru.GameRunning=Far Cry запущен: сначала закройте игру
en.HintGo=If this is right, press %1.
ru.HintGo=Если всё верно, жмите «%1».
en.HintFix=Something needs your attention: see the red lines.
ru.HintFix=Есть что поправить: смотрите красные строки.
en.TipCounter=Tip %1 of %2
ru.TipCounter=Совет %1 из %2
en.DoneTitle=NGPlus %1 is installed.
ru.DoneTitle=NGPlus %1 установлен.
en.DoneNew=Start a new campaign: the mod keeps its own saves.
ru.DoneNew=Начните новую кампанию: у мода свои сохранения.
en.DoneUpdate=Your saves are where they were: carry on.
ru.DoneUpdate=Сохранения на месте, можно продолжать.
en.DoneUninstall=To remove it: Windows Settings › Apps.
ru.DoneUninstall=Удалить мод: Параметры Windows › Приложения.
en.UnitMB=MB
ru.UnitMB=МБ
en.UnitGB=GB
ru.UnitGB=ГБ
en.GuideName=NGPlus guide
ru.GuideName=Руководство NGPlus
en.NotFarCry=This folder has no Bin32\FarCry.exe:%n%1%n%nChoose your Far Cry folder, the one that contains Bin32.
ru.NotFarCry=В этой папке нет Bin32\FarCry.exe:%n%1%n%nВыберите папку Far Cry, ту, где лежит Bin32.
en.DevCheckout=This folder is an NGPlus development checkout (it has .git):%n%1%n%nSetup does not write into it.
ru.DevCheckout=Эта папка — рабочая копия разработчика NGPlus (в ней есть .git):%n%1%n%nУстановщик в неё не пишет.
en.OldGameBox=This Far Cry is version %1:%n%2%n%nNGPlus needs Far Cry patched to 1.4.
ru.OldGameBox=Здесь Far Cry версии %1:%n%2%n%nДля NGPlus нужен Far Cry с патчем 1.4.
en.RunningBox=Far Cry is running. Close the game, then press %1 again.
ru.RunningBox=Far Cry запущен. Закройте игру и снова нажмите «%1».
en.RemoveSaves=Also delete the NGPlus saves, profiles and settings?%n%nThey are in %1%n%nChoose No to keep them for a later install.
ru.RemoveSaves=Удалить также сохранения, профили и настройки NGPlus?%n%nОни лежат в %1%n%nНажмите «Нет», чтобы оставить их для следующей установки.

#include AddBackslash(ArtDir) + "tips.iss"

[InstallDelete]
; The previous version's mod files go as a whole, so no stale script or
; texture stays behind. Saves, profiles and settings (profiles\, system.cfg,
; game.cfg) and language paks the player copied (FCData\) stay.
Type: files; Name: "{app}\Mods\FarCryNGPlus\Bin32\CryGame.dll"
Type: filesandordirs; Name: "{app}\Mods\FarCryNGPlus\Scripts"
Type: filesandordirs; Name: "{app}\Mods\FarCryNGPlus\Textures"
Type: filesandordirs; Name: "{app}\Mods\FarCryNGPlus\Sounds"
Type: filesandordirs; Name: "{app}\Mods\FarCryNGPlus\Objects"
Type: filesandordirs; Name: "{app}\Mods\FarCryNGPlus\CCGF_CACHE"
Type: filesandordirs; Name: "{app}\Mods\FarCryNGPlus\Effects"
Type: filesandordirs; Name: "{app}\Mods\FarCryNGPlus\Materials"
Type: filesandordirs; Name: "{app}\Mods\FarCryNGPlus\Shaders"
Type: filesandordirs; Name: "{app}\Mods\FarCryNGPlus\Levels"
Type: filesandordirs; Name: "{app}\Mods\FarCryNGPlus\profiles\defaults"
Type: files; Name: "{app}\Mods\FarCryNGPlus\Languages\NGPlusTable*.xml"

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#ArtDir}\page_*.png"; Flags: dontcopy

[Icons]
Name: "{autoprograms}\Far Cry NGPlus\Far Cry NGPlus"; Filename: "{app}\FarCry_NGPlus.cmd"; WorkingDir: "{app}"; IconFilename: "{app}\Bin32\FarCry.exe"
Name: "{autoprograms}\Far Cry NGPlus\{cm:GuideName}"; Filename: "{app}\NGPlus_Guide.html"
Name: "{autoprograms}\Far Cry NGPlus\{cm:UninstallProgram,Far Cry NGPlus}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Far Cry NGPlus"; Filename: "{app}\FarCry_NGPlus.cmd"; WorkingDir: "{app}"; IconFilename: "{app}\Bin32\FarCry.exe"; Check: WantDesktopIcon

[Run]
; The finish page's ticks decide (SyncRunList checks the hidden RunList).
; Setup runs elevated: open the guide and start the game as the player.
Filename: "{app}\NGPlus_Guide.html"; Description: "{cm:OpenGuide}"; Flags: postinstall shellexec nowait runasoriginaluser skipifsilent
Filename: "{app}\FarCry_NGPlus.cmd"; WorkingDir: "{app}"; Description: "{cm:PlayNow}"; Flags: postinstall shellexec nowait runasoriginaluser skipifsilent

[Code]
const
  PAGE_COUNT = 5;
  LINES_MAX = 6;
  BM_CLICK = $00F5;
  TIP_MS = 6000;
  { PDA colours, $BBGGRR }
  C_TEXT = $D6DCD6;
  C_DIM = $828C80;
  C_HEAD = $B4BCB2;
  C_ACCENT = $8AD15E;
  C_WARN = $31A2EF;
  C_BAD = $505CE2;
  C_TAB_ON = $E8ECE8;
  C_TAB_OFF = $C0C8C0;
  C_BTN_OFF = $5A645C;
  C_SCREEN = $181C18;     { the PDA screen, (24, 28, 24) }
  C_BTN_FILL = $416627;   { a lit button, (39, 102, 65) }
  C_BTN_DARK = $161C12;   { an unlit button, (18, 28, 22) }
  C_FILL = $82B75D;       { the progress bar, (93, 183, 130) }
  C_FIELD = $0F120E;      { an input field, (14, 18, 15) }
  { line marks }
  MARK_OK = 0;
  MARK_INFO = 1;
  MARK_BAD = 2;

type
  TLines = record
    Icon: array of TNewStaticText;
    Text: array of TNewStaticText;
    Sub: array of TNewStaticText;
    Count, Y, X0, X1: Integer;
  end;

var
  DetectedDir, DetectedSource: String;
  DetectDone: Boolean;
  UpgradeMode, FreshInstallDone: Boolean;
  { drawn UI }
  TabLabel: array[0..4] of TNewStaticText;
  CancelArea, BackArea, NextArea, BrowseArea: TBitmapImage;
  CancelLabel, BackLabel, NextLabel, BrowseLabel: TNewStaticText;
  NextDim: TBitmapImage;
  TitleLabel: array[0..6] of TNewStaticText;
  VersionLabel, HintLabel: TNewStaticText;
  Found, Check: TLines;
  LicenseTick, LicenseCaption, DesktopTick, DesktopCaption: TNewStaticText;
  PlayTick, PlayCaption, GuideTick, GuideCaption: TNewStaticText;
  FileLabel, PercentLabel, TipLabel, TipCountLabel: TNewStaticText;
  ProgressFill: TBitmapImage;
  DoneTitle, DoneSub, DoneUninstall: TNewStaticText;
  TipIndex, TipShown: Integer;
  TipTick: DWord;
  FolderOk, DesktopOn, PlayOn, GuideOn: Boolean;

function GetTickCount: DWord; external 'GetTickCount@kernel32.dll stdcall';

{ ---------------------------------------------------------------- detection }

function IsFarCryDir(const Dir: String): Boolean;
begin
  Result := (Dir <> '') and FileExists(AddBackslash(Dir) + 'Bin32\FarCry.exe');
end;

{ The main game folder of the NGPlus developer is a git checkout: writing the
  release over it would destroy work in progress. }
function IsDevCheckout(const Dir: String): Boolean;
begin
  Result := DirExists(AddBackslash(Dir) + '.git') or FileExists(AddBackslash(Dir) + '.git')
    or FileExists(AddBackslash(Dir) + 'build_ngplus.py');
end;

{ '1.4.0.1405' from Bin32\CrySystem.dll ('' when unreadable). Steam's
  FarCry.exe carries 1.1.0.1230 whatever the patch, so the engine DLL tells. }
function GameVersion(const Dir: String): String;
begin
  if not GetVersionNumbersString(AddBackslash(Dir) + 'Bin32\CrySystem.dll', Result) then
    Result := '';
end;

function ShortVersion(const V: String): String;
var
  P: Integer;
begin
  Result := V;
  P := Pos('.', Result);
  if P > 0 then
  begin
    P := P + Pos('.', Copy(Result, P + 1, Length(Result)));
    if P > Pos('.', Result) then
      Result := Copy(Result, 1, P - 1);
  end;
end;

function IsPatch14(const V: String): Boolean;
begin
  Result := (V = '') or (Pos('1.4.', V) = 1);
end;

{ The NGPlus version in Mods\FarCryNGPlus\ModDesc.txt (_Version_= "x.y.z"),
  '' without an NGPlus there. }
function NgpVersion(const Dir: String): String;
var
  Lines: TArrayOfString;
  I, P: Integer;
  S: String;
begin
  Result := '';
  if not LoadStringsFromFile(AddBackslash(Dir) + 'Mods\FarCryNGPlus\ModDesc.txt', Lines) then
    exit;
  for I := 0 to GetArrayLength(Lines) - 1 do
  begin
    S := Trim(Lines[I]);
    if Pos('_Version_', S) = 1 then
    begin
      P := Pos('"', S);
      if P > 0 then
      begin
        S := Copy(S, P + 1, Length(S));
        P := Pos('"', S);
        if P > 0 then
          Result := Copy(S, 1, P - 1);
      end;
      exit;
    end;
  end;
end;

{ Saves of every NGPlus profile (Mods\FarCryNGPlus\profiles\<p>\savegames). }
function SaveCount(const Dir: String): Integer;
var
  P, S: TFindRec;
  Root: String;
begin
  Result := 0;
  Root := AddBackslash(Dir) + 'Mods\FarCryNGPlus\profiles\';
  if FindFirst(Root + '*', P) then
  try
    repeat
      if (P.Attributes and FILE_ATTRIBUTE_DIRECTORY <> 0) and (P.Name <> '.') and (P.Name <> '..') then
        if FindFirst(Root + P.Name + '\savegames\*.sav', S) then
        try
          repeat
            Result := Result + 1;
          until not FindNext(S);
        finally
          FindClose(S);
        end;
    until not FindNext(P);
  finally
    FindClose(P);
  end;
end;

{ The first Widescreen Fix ASI in Bin32 or a folder ASI loaders read
  ('Bin32\scripts\FarCry.WidescreenFix.asi'), '' when there is none. It
  patches the game for wide screens, which NGPlus does itself; the launcher
  warns at every start too (ngplus_prelaunch.ps1). }
function WidescreenFixFile(const Dir: String): String;
var
  Sub: array[0..2] of String;
  F: TFindRec;
  I: Integer;
begin
  Result := '';
  Sub[0] := 'Bin32';
  Sub[1] := 'Bin32\scripts';
  Sub[2] := 'Bin32\plugins';
  for I := 0 to 2 do
    if (Result = '') and FindFirst(AddBackslash(Dir) + Sub[I] + '\*widescreenfix*.asi', F) then
    try
      repeat
        if F.Attributes and FILE_ATTRIBUTE_DIRECTORY = 0 then
          Result := Sub[I] + '\' + F.Name;
      until (Result <> '') or not FindNext(F);
    finally
      FindClose(F);
    end;
end;

function GameRunning(): Boolean;
begin
  Result := FindWindowByClassName('CryENGINE') <> 0;
end;

function SizeText(const Bytes: Int64): String;
begin
  if Bytes >= 1073741824 then
    Result := Format('%.1f %s', [Bytes / 1073741824.0, CustomMessage('UnitGB')])
  else
    Result := Format('%d %s', [Bytes div 1048576 + 1, CustomMessage('UnitMB')]);
end;

{ The second "quoted" string of a libraryfolders.vdf line, or ''. }
function VdfValue(const Line: String): String;
var
  I, N, Start: Integer;
begin
  Result := '';
  N := 0;
  Start := 0;
  for I := 1 to Length(Line) do
    if Line[I] = '"' then
    begin
      N := N + 1;
      if N = 3 then
        Start := I + 1
      else if N = 4 then
      begin
        Result := Copy(Line, Start, I - Start);
        exit;
      end;
    end;
end;

{ Far Cry in the Steam folder itself or in any library listed in
  steamapps\libraryfolders.vdf ("path" "D:\\SteamLibrary" lines; old files
  use "1" "D:\\SteamLibrary"). }
function FindInSteam(SteamDir: String): String;
var
  Lines: TArrayOfString;
  I: Integer;
  Lib: String;
begin
  Result := '';
  if SteamDir = '' then
    exit;
  StringChangeEx(SteamDir, '/', '\', True);
  Lib := AddBackslash(SteamDir) + 'steamapps\common\FarCry';
  if IsFarCryDir(Lib) then
  begin
    Result := Lib;
    exit;
  end;
  if not LoadStringsFromFile(AddBackslash(SteamDir) + 'steamapps\libraryfolders.vdf', Lines) then
    exit;
  for I := 0 to GetArrayLength(Lines) - 1 do
  begin
    Lib := VdfValue(Lines[I]);
    if (Length(Lib) > 2) and (Lib[2] = ':') then
    begin
      StringChangeEx(Lib, '\\', '\', True);
      Lib := AddBackslash(Lib) + 'steamapps\common\FarCry';
      if IsFarCryDir(Lib) then
      begin
        Result := Lib;
        exit;
      end;
    end;
  end;
end;

{ GOG Galaxy and the GOG offline installer register every game under
  SOFTWARE\GOG.com\Games\<id> with gameName and path. }
function FindInGog(): String;
var
  Ids: TArrayOfString;
  I: Integer;
  Key, Name, Path: String;
begin
  Result := '';
  if not RegGetSubkeyNames(HKLM, 'SOFTWARE\GOG.com\Games', Ids) then
    exit;
  for I := 0 to GetArrayLength(Ids) - 1 do
  begin
    Key := 'SOFTWARE\GOG.com\Games\' + Ids[I];
    if RegQueryStringValue(HKLM, Key, 'gameName', Name) and (Lowercase(Trim(Name)) = 'far cry')
      and RegQueryStringValue(HKLM, Key, 'path', Path) and IsFarCryDir(Path) then
    begin
      Result := Path;
      exit;
    end;
  end;
end;

{ Retail and other installers: an uninstall entry named "Far Cry" with an
  install location. }
function FindInUninstallList(const RootKey: Integer): String;
var
  Keys: TArrayOfString;
  I: Integer;
  Key, Name, Path: String;
begin
  Result := '';
  if not RegGetSubkeyNames(RootKey, 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall', Keys) then
    exit;
  for I := 0 to GetArrayLength(Keys) - 1 do
  begin
    Key := 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\' + Keys[I];
    if RegQueryStringValue(RootKey, Key, 'DisplayName', Name) and (Lowercase(Trim(Name)) = 'far cry')
      and RegQueryStringValue(RootKey, Key, 'InstallLocation', Path) and IsFarCryDir(Path) then
    begin
      Result := Path;
      exit;
    end;
  end;
end;

{ Ubisoft Connect lists its games under SOFTWARE\Ubisoft\Launcher\Installs\<id>
  with InstallDir; the id of Far Cry is not documented, so every install is
  checked for Bin32\FarCry.exe. }
function FindInUbisoft(): String;
var
  Ids: TArrayOfString;
  I: Integer;
  Path: String;
begin
  Result := '';
  if not RegGetSubkeyNames(HKLM, 'SOFTWARE\Ubisoft\Launcher\Installs', Ids) then
    exit;
  for I := 0 to GetArrayLength(Ids) - 1 do
    if RegQueryStringValue(HKLM, 'SOFTWARE\Ubisoft\Launcher\Installs\' + Ids[I], 'InstallDir', Path) then
    begin
      StringChangeEx(Path, '/', '\', True);
      if IsFarCryDir(Path) then
      begin
        Result := RemoveBackslashUnlessRoot(Path);
        exit;
      end;
    end;
end;

function DetectFarCryDir(): String;
var
  SteamDir: String;
begin
  if DetectDone then
  begin
    Result := DetectedDir;
    exit;
  end;
  DetectDone := True;
  DetectedDir := '';
  DetectedSource := 'Steam';
  if RegQueryStringValue(HKCU, 'Software\Valve\Steam', 'SteamPath', SteamDir) then
    DetectedDir := FindInSteam(SteamDir);
  if (DetectedDir = '') and RegQueryStringValue(HKLM, 'SOFTWARE\Valve\Steam', 'InstallPath', SteamDir) then
    DetectedDir := FindInSteam(SteamDir);
  if DetectedDir = '' then
  begin
    DetectedSource := 'Gog';
    DetectedDir := FindInGog();
  end;
  if DetectedDir = '' then
  begin
    DetectedSource := 'Ubisoft';
    DetectedDir := FindInUbisoft();
  end;
  if DetectedDir = '' then
  begin
    DetectedSource := 'List';
    DetectedDir := FindInUninstallList(HKLM);
    if (DetectedDir = '') and IsWin64 then
      DetectedDir := FindInUninstallList(HKLM64);
    if DetectedDir = '' then
      DetectedDir := FindInUninstallList(HKCU);
  end;
  Result := DetectedDir;
end;

function DefaultFarCryDir(Param: String): String;
begin
  Result := DetectFarCryDir();
  if Result = '' then
    Result := ExpandConstant('{commonpf32}\Ubisoft\Crytek\Far Cry');
end;

{ Where the folder in the field came from, as a word for the found line. }
function SourceText(const Dir: String): String;
begin
  if (WizardForm.PrevAppDir <> '') and (CompareText(RemoveBackslashUnlessRoot(Dir), RemoveBackslashUnlessRoot(WizardForm.PrevAppDir)) = 0) then
    Result := CustomMessage('SrcPrev')
  else if (DetectedDir <> '') and (CompareText(RemoveBackslashUnlessRoot(Dir), RemoveBackslashUnlessRoot(DetectedDir)) = 0) then
    Result := CustomMessage('Src' + DetectedSource)
  else
    Result := CustomMessage('SrcManual');
end;

{ '' when NGPlus may go into Dir, else the reason it may not (a message box text). }
function TargetDirProblem(const Dir: String): String;
var
  V: String;
begin
  Result := '';
  if IsDevCheckout(Dir) then
    Result := FmtMessage(CustomMessage('DevCheckout'), [Dir])
  else if not IsFarCryDir(Dir) then
    Result := FmtMessage(CustomMessage('NotFarCry'), [Dir])
  else
  begin
    V := GameVersion(Dir);
    if not IsPatch14(V) then
      Result := FmtMessage(CustomMessage('OldGameBox'), [ShortVersion(V), Dir]);
  end;
end;

function WantDesktopIcon(): Boolean;
begin
  Result := DesktopOn;
end;

{ ---------------------------------------------------------------- drawn UI }

function DX(const X: Integer): Integer;
begin
  Result := X * WizardForm.ClientWidth div {#DesignW};
end;

function DY(const Y: Integer): Integer;
begin
  Result := Y * WizardForm.ClientHeight div {#DesignH};
end;

{ Upper-case titles are spaced like the PDA's panel titles. }
function Spaced(const S: String): String;
var
  I: Integer;
begin
  Result := '';
  for I := 1 to Length(S) do
  begin
    Result := Result + S[I];
    if I < Length(S) then
      Result := Result + #8202;
  end;
end;

function NewLabel(const X0, Y0, X1, Px: Integer; const Face: String; const Color: TColor): TNewStaticText;
begin
  Result := TNewStaticText.Create(WizardForm);
  Result.Parent := WizardForm;
  Result.AutoSize := False;
  Result.WordWrap := False;
  Result.StyleElements := [seClient, seBorder];
  Result.Font.Name := Face;
  Result.Font.Height := -DY(Px);
  Result.Font.Color := Color;
  Result.Left := DX(X0);
  Result.Top := DY(Y0);
  Result.Width := DX(X1) - DX(X0);
  Result.Height := DY(Px * 3 div 2);
  Result.Visible := False;
end;

{ Labels that change while their page is up are opaque: Inno repaints a
  transparent label over the wizard background only when the page changes. }
procedure Opaque(const Lbl: TNewStaticText; const Color: TColor);
begin
  { [] (no style at all): with seBorder alone the style draws the text dark }
  Lbl.StyleElements := [];
  Lbl.Color := Color;
end;

{ A transparent click area over a drawn box. }
function NewArea(const X0, Y0, X1, Y1: Integer; const OnClick: TNotifyEvent): TBitmapImage;
begin
  Result := TBitmapImage.Create(WizardForm);
  Result.Parent := WizardForm;
  Result.SetBounds(DX(X0), DY(Y0), DX(X1) - DX(X0), DY(Y1) - DY(Y0));
  Result.BackColor := clNone;   { keeps the drawn box visible }
  Result.Cursor := crHand;
  Result.OnClick := OnClick;
  Result.Visible := False;
end;

{ A centred label on a drawn button, clickable like its box. }
function NewButtonLabel(const X0, Y0, X1, Y1: Integer; const OnClick: TNotifyEvent): TNewStaticText;
begin
  Result := NewLabel(X0, Y0, X1, 19, 'Bahnschrift SemiBold', C_TAB_OFF);
  Result.Alignment := taCenter;
  Result.Top := DY((Y0 + Y1) div 2) - Result.Height div 2 + DY(1);
  Result.Cursor := crHand;
  Result.OnClick := OnClick;
end;

function NewTick(const X0, Y0: Integer; const OnClick: TNotifyEvent): TNewStaticText;
begin
  Result := NewLabel(X0, Y0 - 3, X0 + 22, 18, 'Segoe UI Symbol', C_ACCENT);
  Result.Caption := #$2713;
  Result.Alignment := taCenter;
  Result.Cursor := crHand;
  Result.OnClick := OnClick;
end;

function NewCaption(const X0, Y0, X1: Integer; const Msg: String; const OnClick: TNotifyEvent): TNewStaticText;
begin
  Result := NewLabel(X0 + 30, Y0 - 2, X1, 17, 'Bahnschrift', C_TEXT);
  Result.Caption := CustomMessage(Msg);
  Result.Cursor := crHand;
  Result.OnClick := OnClick;
end;

procedure InitLines(var L: TLines; const X0, X1: Integer);
var
  I: Integer;
begin
  SetArrayLength(L.Icon, LINES_MAX);
  SetArrayLength(L.Text, LINES_MAX);
  SetArrayLength(L.Sub, LINES_MAX);
  L.X0 := X0;
  L.X1 := X1;
  for I := 0 to LINES_MAX - 1 do
  begin
    L.Icon[I] := NewLabel(X0, 0, X0 + 26, 18, 'Segoe UI Symbol', C_ACCENT);
    L.Text[I] := NewLabel(X0 + 28, 0, X1, 18, 'Bahnschrift', C_TEXT);
    L.Sub[I] := NewLabel(X0 + 28, 0, X1, 15, 'Bahnschrift', C_DIM);
    Opaque(L.Icon[I], C_SCREEN);
    Opaque(L.Text[I], C_SCREEN);
    Opaque(L.Sub[I], C_SCREEN);
  end;
end;

procedure ClearLines(var L: TLines; const Y: Integer);
var
  I: Integer;
begin
  for I := 0 to LINES_MAX - 1 do
  begin
    L.Icon[I].Visible := False;
    L.Text[I].Visible := False;
    L.Sub[I].Visible := False;
  end;
  L.Count := 0;
  L.Y := Y;
end;

{ Design pixels a wrapped label takes. }
function WrappedHeight(const Lbl: TNewStaticText; const Caption: String): Integer;
begin
  Lbl.WordWrap := True;
  Lbl.Height := DY(120);
  Lbl.Caption := Caption;
  Lbl.AdjustHeight;
  Result := (Lbl.Height * {#DesignH} + WizardForm.ClientHeight - 1) div WizardForm.ClientHeight;
end;

procedure AddLine(var L: TLines; const Mark: Integer; const Text, Sub: String);
var
  I: Integer;
begin
  if L.Count >= LINES_MAX then
    exit;
  I := L.Count;
  L.Icon[I].Top := DY(L.Y - 2);
  L.Text[I].Top := DY(L.Y);
  case Mark of
    MARK_OK:   begin L.Icon[I].Caption := #$2713; L.Icon[I].Font.Color := C_ACCENT; end;
    MARK_INFO: begin L.Icon[I].Caption := #$21BB; L.Icon[I].Font.Color := C_WARN; end;
  else
    begin L.Icon[I].Caption := #$2717; L.Icon[I].Font.Color := C_BAD; end;
  end;
  L.Y := L.Y + WrappedHeight(L.Text[I], Text);
  L.Icon[I].Visible := True;
  L.Text[I].Visible := True;
  if Sub <> '' then
  begin
    L.Sub[I].Top := DY(L.Y);
    L.Y := L.Y + WrappedHeight(L.Sub[I], Sub);
    L.Sub[I].Visible := True;
  end;
  L.Y := L.Y + 12;
  L.Count := L.Count + 1;
end;

procedure SetBack(const Page: String);
var
  Images: TArrayOfGraphic;
  I: Integer;
begin
  SetArrayLength(Images, 3);
  for I := 0 to 2 do
  begin
    Images[I] := TPngImage.Create;
    Images[I].LoadFromFile(ExpandConstant('{tmp}\page_' + Page + '_' + IntToStr(I) + '.png'));
  end;
  try
    WizardSetBackImage(Images, True, True, 255);
  finally
    for I := 0 to 2 do
      Images[I].Free;
  end;
end;

{ The dark style leaves the licence text dark on a dark field. Unstyle the
  field's client area and load the text again as RTF in the PDA's text
  colour, so it does not depend on the style. The file is wrapped at about
  80 columns: its lines join into paragraphs, blank lines part them. }
procedure StyleLicense();
var
  I: Integer;
  Rtf, Line: String;
  InPara: Boolean;
begin
  WizardForm.LicenseMemo.StyleElements := [seBorder];
  WizardForm.LicenseMemo.Color := C_FIELD;
  Rtf := '{\rtf1\ansi\deff0{\fonttbl{\f0 Bahnschrift;}}{\colortbl;\red200\green208\blue200;}\f0\fs18\cf1\sa120 ';
  InPara := False;
  for I := 0 to WizardForm.LicenseMemo.Lines.Count - 1 do
  begin
    Line := Trim(WizardForm.LicenseMemo.Lines[I]);
    if Line = '' then
    begin
      if InPara then
        Rtf := Rtf + '\par ';
      InPara := False;
    end
    else
    begin
      StringChangeEx(Line, '\', '\\', True);
      StringChangeEx(Line, '{', '\{', True);
      StringChangeEx(Line, '}', '\}', True);
      if InPara then
        Rtf := Rtf + ' ';
      Rtf := Rtf + Line;
      InPara := True;
    end;
  end;
  WizardForm.LicenseMemo.RTFText := Rtf + '}';
end;

procedure ClickNative(const Button: TNewButton);
begin
  if Button.Enabled then
    PostMessage(Button.Handle, BM_CLICK, 0, 0);
end;

procedure NextClick(Sender: TObject);
begin
  ClickNative(WizardForm.NextButton);
end;

procedure BackClick(Sender: TObject);
begin
  ClickNative(WizardForm.BackButton);
end;

procedure CancelClick(Sender: TObject);
begin
  ClickNative(WizardForm.CancelButton);
end;

procedure BrowseClick(Sender: TObject);
begin
  ClickNative(WizardForm.DirBrowseButton);
end;

procedure RefreshButtons();
begin
  NextDim.Visible := NextLabel.Visible and not WizardForm.NextButton.Enabled;
  if WizardForm.NextButton.Enabled then
  begin
    NextLabel.Font.Color := C_TAB_ON;
    NextLabel.Color := C_BTN_FILL;
  end
  else
  begin
    NextLabel.Font.Color := C_BTN_OFF;
    NextLabel.Color := C_BTN_DARK;
  end;
end;

procedure LicenseToggle(Sender: TObject);
begin
  LicenseTick.Visible := not LicenseTick.Visible;
  WizardForm.LicenseAcceptedRadio.Checked := LicenseTick.Visible;
  WizardForm.LicenseNotAcceptedRadio.Checked := not LicenseTick.Visible;
  WizardForm.NextButton.Enabled := LicenseTick.Visible;
  RefreshButtons();
end;

procedure DesktopToggle(Sender: TObject);
begin
  DesktopOn := not DesktopOn;
  DesktopTick.Visible := DesktopOn;
end;

procedure PlayCaptionUpdate();
begin
  if PlayOn then
    NextLabel.Caption := CustomMessage('BtnPlay')
  else
    NextLabel.Caption := CustomMessage('BtnClose');
end;

procedure PlayToggle(Sender: TObject);
begin
  PlayOn := not PlayOn;
  PlayTick.Visible := PlayOn;
  PlayCaptionUpdate();
end;

procedure GuideToggle(Sender: TObject);
begin
  GuideOn := not GuideOn;
  GuideTick.Visible := GuideOn;
end;

{ A folder path that fits a status line's sub-label. }
function ShortPath(var L: TLines; const Dir: String): String;
begin
  Result := MinimizePathName(Dir, L.Sub[0].Font, L.Sub[0].Width);
end;

{ The found / check lines for Dir. Returns False when something blocks the
  install (a red line). }
function DescribeFolder(var L: TLines; const Dir: String; const Welcome: Boolean): Boolean;
var
  V, Ngp, Wsf: String;
  Free, Total: Int64;
  Saves: Integer;
begin
  Result := True;
  if IsDevCheckout(Dir) then
  begin
    AddLine(L, MARK_BAD, CustomMessage('DevFolder'), ShortPath(L, Dir));
    Result := False;
    exit;
  end;
  if not IsFarCryDir(Dir) then
  begin
    if Welcome then
      AddLine(L, MARK_BAD, CustomMessage('GameNotFound'), CustomMessage('GameNotFoundSub'))
    else
      AddLine(L, MARK_BAD, CustomMessage('NoExe'), '');
    Result := False;
    exit;
  end;
  V := GameVersion(Dir);
  if not IsPatch14(V) then
  begin
    AddLine(L, MARK_BAD, FmtMessage(CustomMessage('OldGame'), [ShortVersion(V)]), ShortPath(L, Dir));
    Result := False;
  end
  else if Welcome then
    AddLine(L, MARK_OK, FmtMessage(CustomMessage('GameFound'), [ShortVersion(V), SourceText(Dir)]), ShortPath(L, Dir))
  else
    AddLine(L, MARK_OK, FmtMessage(CustomMessage('ExeOk'), [ShortVersion(V)]), '');
  Wsf := WidescreenFixFile(Dir);
  if Wsf <> '' then
    AddLine(L, MARK_INFO, CustomMessage('WidescreenFix'), Wsf);
  Ngp := NgpVersion(Dir);
  if Ngp = '' then
    AddLine(L, MARK_OK, CustomMessage('NgpNew'), '')
  else
  begin
    if Ngp = '{#AppVersion}' then
      AddLine(L, MARK_INFO, FmtMessage(CustomMessage('NgpSame'), [Ngp]), '')
    else
      AddLine(L, MARK_INFO, FmtMessage(CustomMessage('NgpUpdate'), [Ngp, '{#AppVersion}']), '');
    Saves := SaveCount(Dir);
    if Saves > 0 then
      AddLine(L, MARK_OK, CustomMessage('SavesKept'), FmtMessage(CustomMessage('SavesCount'), [IntToStr(Saves)]))
    else
      AddLine(L, MARK_OK, CustomMessage('SavesKept'), '');
  end;
  if GetSpaceOnDisk64(Dir, Free, Total) then
  begin
    if Free < {#PayloadBytes} then
    begin
      AddLine(L, MARK_BAD, FmtMessage(CustomMessage('SpaceLow'), [SizeText({#PayloadBytes}), ExtractFileDrive(Dir), SizeText(Free)]), '');
      Result := False;
    end
    else
      AddLine(L, MARK_OK, FmtMessage(CustomMessage('SpaceOk'), [SizeText({#PayloadBytes}), ExtractFileDrive(Dir), SizeText(Free)]), '');
  end;
  if GameRunning() then
  begin
    AddLine(L, MARK_BAD, CustomMessage('GameRunning'), '');
    Result := False;
  end;
end;

procedure DirChange(Sender: TObject);
begin
  ClearLines(Check, {#CheckY0} + 40);
  FolderOk := DescribeFolder(Check, WizardForm.DirEdit.Text, False);
  WizardForm.NextButton.Enabled := FolderOk;
  RefreshButtons();
end;

procedure ShowTip(const N: Integer);
begin
  TipIndex := N;
  TipLabel.Caption := CustomMessage('Tip' + IntToStr(N));
  TipCountLabel.Caption := FmtMessage(CustomMessage('TipCounter'), [IntToStr(N), '{#TipCount}']);
  TipTick := GetTickCount();
  TipShown := TipShown + 1;
end;

procedure HideAll();
var
  I: Integer;
begin
  for I := 0 to 6 do
    TitleLabel[I].Visible := False;
  VersionLabel.Visible := False;
  HintLabel.Visible := False;
  ClearLines(Found, 0);
  ClearLines(Check, 0);
  BackArea.Visible := False;
  BackLabel.Visible := False;
  CancelArea.Visible := False;
  CancelLabel.Visible := False;
  NextArea.Visible := False;
  NextLabel.Visible := False;
  NextDim.Visible := False;
  LicenseTick.Visible := False;
  LicenseCaption.Visible := False;
  DesktopTick.Visible := False;
  PlayTick.Visible := False;
  GuideTick.Visible := False;
  WizardForm.LicenseMemo.Visible := False;
  WizardForm.DirEdit.Visible := False;
  BrowseArea.Visible := False;
  BrowseLabel.Visible := False;
  DesktopCaption.Visible := False;
  FileLabel.Visible := False;
  PercentLabel.Visible := False;
  ProgressFill.Visible := False;
  TipLabel.Visible := False;
  TipCountLabel.Visible := False;
  DoneTitle.Visible := False;
  DoneSub.Visible := False;
  DoneUninstall.Visible := False;
  PlayCaption.Visible := False;
  GuideCaption.Visible := False;
end;

procedure ShowButtons(const Cancel, Back, Next: Boolean; const NextCaption: String);
begin
  CancelArea.Visible := Cancel;
  CancelLabel.Visible := Cancel;
  BackArea.Visible := Back;
  BackLabel.Visible := Back;
  NextArea.Visible := Next;
  NextLabel.Visible := Next;
  NextLabel.Caption := NextCaption;
  RefreshButtons();
end;

procedure ShowWelcome();
var
  Dir: String;
  Ok: Boolean;
begin
  SetBack('welcome');
  VersionLabel.Visible := True;
  TitleLabel[0].Visible := True;
  Dir := WizardForm.DirEdit.Text;
  ClearLines(Found, {#FoundY0} + 44);
  Ok := DescribeFolder(Found, Dir, True);
  UpgradeMode := Ok and (NgpVersion(Dir) <> '');
  HintLabel.Top := DY(Found.Y + 14);
  if UpgradeMode then
  begin
    HintLabel.Caption := FmtMessage(CustomMessage('HintGo'), [CustomMessage('BtnUpdate')]);
    ShowButtons(True, False, True, CustomMessage('BtnUpdate'));
  end
  else
  begin
    if Ok then
      HintLabel.Caption := FmtMessage(CustomMessage('HintGo'), [CustomMessage('BtnNext')])
    else
      HintLabel.Caption := CustomMessage('HintFix');
    ShowButtons(True, False, True, CustomMessage('BtnNext'));
  end;
  HintLabel.Visible := True;
end;

procedure ShowLicense();
begin
  SetBack('license');
  TitleLabel[1].Visible := True;
  WizardForm.LicenseMemo.Visible := True;
  LicenseTick.Visible := WizardForm.LicenseAcceptedRadio.Checked;
  LicenseCaption.Visible := True;
  ShowButtons(True, True, True, CustomMessage('BtnNext'));
end;

procedure ShowFolder();
begin
  SetBack('folder');
  TitleLabel[2].Visible := True;
  TitleLabel[3].Visible := True;
  WizardForm.DirEdit.Visible := True;
  BrowseArea.Visible := True;
  BrowseLabel.Visible := True;
  DesktopCaption.Visible := True;
  DesktopTick.Visible := DesktopOn;
  ShowButtons(True, True, True, CustomMessage('BtnInstall'));
  DirChange(nil);
end;

procedure ShowInstall();
begin
  SetBack('install');
  TitleLabel[4].Visible := True;
  TitleLabel[5].Visible := True;
  FileLabel.Visible := True;
  PercentLabel.Visible := True;
  ProgressFill.Width := 0;
  ProgressFill.Visible := True;
  TipLabel.Visible := True;
  TipCountLabel.Visible := True;
  ShowTip(1 + Random({#TipCount}));
  ShowButtons(True, False, False, '');
end;

procedure ShowDone();
begin
  SetBack('finish');
  VersionLabel.Visible := True;
  TitleLabel[6].Visible := True;
  DoneTitle.Caption := FmtMessage(CustomMessage('DoneTitle'), ['{#AppVersion}']);
  if UpgradeMode then
    DoneSub.Caption := CustomMessage('DoneUpdate')
  else
    DoneSub.Caption := CustomMessage('DoneNew');
  DoneTitle.Visible := True;
  DoneSub.Visible := True;
  DoneUninstall.Visible := True;
  PlayCaption.Visible := True;
  GuideCaption.Visible := True;
  PlayOn := True;
  GuideOn := not UpgradeMode;
  PlayTick.Visible := PlayOn;
  GuideTick.Visible := GuideOn;
  ShowButtons(False, False, True, CustomMessage('BtnPlay'));
  PlayCaptionUpdate();
end;

procedure HideStock();
var
  B: TNewButton;
begin
  WizardForm.OuterNotebook.Visible := False;
  WizardForm.Bevel.Visible := False;
  { The stock buttons stay alive (Enter, Esc, focus) but off screen. }
  B := WizardForm.NextButton;     B.Left := -B.Width - 600;
  B := WizardForm.BackButton;     B.Left := -B.Width - 900;
  B := WizardForm.CancelButton;   B.Left := -B.Width - 1200;
end;

procedure BuildUi();
var
  I: Integer;
  Steps: array[0..4] of String;
  Stage: String;
begin
  ExtractTemporaryFile('page_welcome_0.png'); ExtractTemporaryFile('page_welcome_1.png'); ExtractTemporaryFile('page_welcome_2.png');
  ExtractTemporaryFile('page_license_0.png'); ExtractTemporaryFile('page_license_1.png'); ExtractTemporaryFile('page_license_2.png');
  ExtractTemporaryFile('page_folder_0.png'); ExtractTemporaryFile('page_folder_1.png'); ExtractTemporaryFile('page_folder_2.png');
  ExtractTemporaryFile('page_install_0.png'); ExtractTemporaryFile('page_install_1.png'); ExtractTemporaryFile('page_install_2.png');
  ExtractTemporaryFile('page_finish_0.png'); ExtractTemporaryFile('page_finish_1.png'); ExtractTemporaryFile('page_finish_2.png');

  Steps[0] := 'StepWelcome'; Steps[1] := 'StepLicense'; Steps[2] := 'StepFolder';
  Steps[3] := 'StepInstall'; Steps[4] := 'StepDone';
  for I := 0 to PAGE_COUNT - 1 do
  begin
    TabLabel[I] := NewLabel(0, {#TabY0}, 10, 19, 'Bahnschrift SemiBold', C_TAB_OFF);
    TabLabel[I].Alignment := taCenter;
    TabLabel[I].Caption := IntToStr(I + 1) + '  ' + CustomMessage(Steps[I]);
    TabLabel[I].Visible := True;
  end;
  TabLabel[0].Left := DX({#Tab0X0}); TabLabel[0].Width := DX({#Tab0X1}) - DX({#Tab0X0});
  TabLabel[1].Left := DX({#Tab1X0}); TabLabel[1].Width := DX({#Tab1X1}) - DX({#Tab1X0});
  TabLabel[2].Left := DX({#Tab2X0}); TabLabel[2].Width := DX({#Tab2X1}) - DX({#Tab2X0});
  TabLabel[3].Left := DX({#Tab3X0}); TabLabel[3].Width := DX({#Tab3X1}) - DX({#Tab3X0});
  TabLabel[4].Left := DX({#Tab4X0}); TabLabel[4].Width := DX({#Tab4X1}) - DX({#Tab4X0});
  for I := 0 to PAGE_COUNT - 1 do
    TabLabel[I].Top := DY(({#TabY0} + {#TabY1}) div 2) - TabLabel[I].Height div 2 + DY(1);

  TitleLabel[0] := NewLabel({#FoundX0} + 14, {#FoundY0} + 10, {#FoundX1} - 10, 15, 'Bahnschrift SemiBold', C_HEAD);
  TitleLabel[0].Caption := Spaced(CustomMessage('TitleFound'));
  TitleLabel[1] := NewLabel({#LicenseX0} + 14, {#LicenseY0} + 10, {#LicenseX1} - 10, 15, 'Bahnschrift SemiBold', C_HEAD);
  TitleLabel[1].Caption := Spaced(CustomMessage('TitleLicense'));
  TitleLabel[2] := NewLabel({#DirPanelX0} + 14, {#DirPanelY0} + 10, {#DirPanelX1} - 10, 15, 'Bahnschrift SemiBold', C_HEAD);
  TitleLabel[2].Caption := Spaced(CustomMessage('TitleFolder'));
  TitleLabel[3] := NewLabel({#CheckX0} + 14, {#CheckY0} + 10, {#CheckX1} - 10, 15, 'Bahnschrift SemiBold', C_HEAD);
  TitleLabel[3].Caption := Spaced(CustomMessage('TitleCheck'));
  TitleLabel[4] := NewLabel({#ProgressX0} + 14, {#ProgressY0} + 10, {#ProgressX1} - 10, 15, 'Bahnschrift SemiBold', C_HEAD);
  TitleLabel[4].Caption := Spaced(CustomMessage('TitleInstall'));
  TitleLabel[5] := NewLabel({#TipX0} + 14, {#TipY0} + 10, {#TipX1} - 10, 15, 'Bahnschrift SemiBold', C_HEAD);
  TitleLabel[5].Caption := Spaced(CustomMessage('TitleTip'));
  TitleLabel[6] := NewLabel({#DoneX0} + 14, {#DoneY0} + 10, {#DoneX1} - 10, 15, 'Bahnschrift SemiBold', C_HEAD);
  TitleLabel[6].Caption := Spaced(CustomMessage('TitleDone'));

  Stage := '';
#if ReleaseStage == "alpha"
  Stage := ' · ' + CustomMessage('StageAlpha');
#endif
  VersionLabel := NewLabel({#VersionX0}, {#VersionY0} - 8, {#VersionX0} + 280, 16, 'Bahnschrift', C_ACCENT);
  VersionLabel.Caption := FmtMessage(CustomMessage('VersionLine'), ['{#AppVersion}']) + Stage;
  HintLabel := NewLabel({#FoundX0} + 20, 0, {#FoundX1} - 16, 16, 'Bahnschrift', C_DIM);

  InitLines(Found, {#FoundX0} + 18, {#FoundX1} - 12);
  InitLines(Check, {#CheckX0} + 18, {#CheckX1} - 12);

  { buttons }
  CancelArea := NewArea({#CancelX0}, {#CancelY0}, {#CancelX1}, {#CancelY1}, @CancelClick);
  CancelLabel := NewButtonLabel({#CancelX0}, {#CancelY0}, {#CancelX1}, {#CancelY1}, @CancelClick);
  CancelLabel.Caption := CustomMessage('BtnCancel');
  BackArea := NewArea({#BackX0}, {#BackY0}, {#BackX1}, {#BackY1}, @BackClick);
  BackLabel := NewButtonLabel({#BackX0}, {#BackY0}, {#BackX1}, {#BackY1}, @BackClick);
  BackLabel.Caption := CustomMessage('BtnBack');
  NextArea := NewArea({#NextX0}, {#NextY0}, {#NextX1}, {#NextY1}, @NextClick);
  NextDim := TBitmapImage.Create(WizardForm);
  NextDim.Parent := WizardForm;
  NextDim.SetBounds(DX({#NextX0}), DY({#NextY0}), DX({#NextX1}) - DX({#NextX0}), DY({#NextY1}) - DY({#NextY0}));
  NextDim.BackColor := C_BTN_DARK;
  NextDim.Visible := False;
  NextLabel := NewButtonLabel({#NextX0} + 3, {#NextY0}, {#NextX1} - 3, {#NextY1}, @NextClick);
  Opaque(NextLabel, C_BTN_FILL);

  { licence }
  WizardForm.LicenseMemo.Parent := WizardForm;
  WizardForm.LicenseMemo.SetBounds(DX({#LicenseMemoX0}), DY({#LicenseMemoY0}), DX({#LicenseMemoX1}) - DX({#LicenseMemoX0}), DY({#LicenseMemoY1}) - DY({#LicenseMemoY0}));
  StyleLicense();
  WizardForm.LicenseAcceptedRadio.Parent := WizardForm;
  WizardForm.LicenseAcceptedRadio.Left := -2000;
  WizardForm.LicenseNotAcceptedRadio.Parent := WizardForm;
  WizardForm.LicenseNotAcceptedRadio.Left := -2000;
  LicenseTick := NewTick({#LicenseCheckX0} - 2, {#LicenseCheckY0}, @LicenseToggle);
  LicenseCaption := NewCaption({#LicenseCheckX0}, {#LicenseCheckY0}, {#LicenseX1} - 16, 'LicenseAccept', @LicenseToggle);

  { folder }
  WizardForm.DirEdit.Parent := WizardForm;
  WizardForm.DirEdit.SetBounds(DX({#DirEditX0}), DY({#DirEditY0}), DX({#DirEditX1}) - DX({#DirEditX0}), DY({#DirEditY1}) - DY({#DirEditY0}));
  WizardForm.DirEdit.Font.Name := 'Bahnschrift';
  WizardForm.DirEdit.Font.Height := -DY(17);
  WizardForm.DirEdit.OnChange := @DirChange;
  WizardForm.DirBrowseButton.Parent := WizardForm;
  WizardForm.DirBrowseButton.Left := -2000;
  BrowseArea := NewArea({#BrowseX0}, {#BrowseY0}, {#BrowseX1}, {#BrowseY1}, @BrowseClick);
  BrowseLabel := NewButtonLabel({#BrowseX0}, {#BrowseY0}, {#BrowseX1}, {#BrowseY1}, @BrowseClick);
  BrowseLabel.Caption := CustomMessage('BtnBrowse');
  DesktopTick := NewTick({#DesktopCheckX0} - 2, {#DesktopCheckY0}, @DesktopToggle);
  DesktopOn := True;
  DesktopCaption := NewCaption({#DesktopCheckX0}, {#DesktopCheckY0}, {#CheckX1} - 16, 'DesktopIcon', @DesktopToggle);

  { install }
  FileLabel := NewLabel({#TrackX0}, {#ProgressY0} + 44, {#TrackX1}, 15, 'Bahnschrift', C_DIM);
  WizardForm.FilenameLabel.Visible := False;
  ProgressFill := TBitmapImage.Create(WizardForm);
  ProgressFill.Parent := WizardForm;
  ProgressFill.SetBounds(DX({#TrackX0}), DY({#TrackY0}), 0, DY({#TrackY1}) - DY({#TrackY0}));
  ProgressFill.BackColor := C_FILL;
  ProgressFill.Visible := False;
  PercentLabel := NewLabel({#TrackX1} - 100, {#TrackY1} + 10, {#TrackX1}, 18, 'Bahnschrift SemiBold', C_ACCENT);
  PercentLabel.Alignment := taRightJustify;
  Opaque(FileLabel, C_SCREEN);
  Opaque(PercentLabel, C_SCREEN);
  TipLabel := NewLabel({#TipX0} + 20, {#TipY0} + 44, {#TipX1} - 20, 19, 'Bahnschrift', C_TEXT);
  TipLabel.WordWrap := True;
  TipLabel.Height := DY(140);
  TipCountLabel := NewLabel({#TipX0} + 20, {#TipY1} - 40, {#TipX1} - 20, 15, 'Bahnschrift', C_DIM);
  Opaque(TipLabel, C_SCREEN);
  Opaque(TipCountLabel, C_SCREEN);

  { finish }
  DoneTitle := NewLabel({#DoneX0} + 20, {#DoneY0} + 44, {#DoneX1} - 16, 22, 'Bahnschrift SemiBold', C_TEXT);
  DoneSub := NewLabel({#DoneX0} + 20, {#DoneY0} + 82, {#DoneX1} - 16, 17, 'Bahnschrift', C_DIM);
  PlayTick := NewTick({#PlayCheckX0} - 2, {#PlayCheckY0}, @PlayToggle);
  PlayCaption := NewCaption({#PlayCheckX0}, {#PlayCheckY0}, {#DoneX1} - 16, 'PlayNow', @PlayToggle);
  GuideTick := NewTick({#GuideCheckX0} - 2, {#GuideCheckY0}, @GuideToggle);
  GuideCaption := NewCaption({#GuideCheckX0}, {#GuideCheckY0}, {#DoneX1} - 16, 'OpenGuide', @GuideToggle);
  DoneUninstall := NewLabel({#DoneX0} + 20, {#DoneY1} - 40, {#DoneX1} - 16, 15, 'Bahnschrift', C_DIM);
  DoneUninstall.Caption := CustomMessage('DoneUninstall');

  HideStock();
end;

procedure LightTab(const N: Integer);
var
  I: Integer;
begin
  for I := 0 to PAGE_COUNT - 1 do
    if I = N then
      TabLabel[I].Font.Color := C_TAB_ON
    else
      TabLabel[I].Font.Color := C_TAB_OFF;
end;

{ ---------------------------------------------------------------- events }

function InitializeSetup(): Boolean;
begin
  Result := True;
  if ExpandConstant('{param:DETECTONLY|0}') = '1' then
  begin
    Log('NGPlus detected Far Cry folder: [' + DetectFarCryDir() + ']');
    Result := False;
  end;
end;

procedure InitializeWizard();
begin
  BuildUi();
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  HideStock();
  HideAll();
  case CurPageID of
    wpWelcome:              begin LightTab(0); ShowWelcome(); end;
    wpLicense:              begin LightTab(1); ShowLicense(); end;
    wpSelectDir:            begin LightTab(2); ShowFolder(); end;
    wpPreparing, wpInstalling: begin LightTab(3); ShowInstall(); end;
    wpFinished:             begin LightTab(4); ShowDone(); end;
  end;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := UpgradeMode and ((PageID = wpLicense) or (PageID = wpSelectDir));
end;

{ The finish page's ticks decide which [Run] entries run: Inno runs a
  postinstall entry when its (hidden) RunList box is checked. }
procedure SyncRunList();
var
  I: Integer;
begin
  for I := 0 to WizardForm.RunList.Items.Count - 1 do
    if WizardForm.RunList.ItemCaption[I] = CustomMessage('OpenGuide') then
      WizardForm.RunList.Checked[I] := GuideOn
    else if WizardForm.RunList.ItemCaption[I] = CustomMessage('PlayNow') then
      WizardForm.RunList.Checked[I] := PlayOn;
  Log(Format('NGPlus finish: guide %d, play %d, %d run entries', [Ord(GuideOn), Ord(PlayOn), WizardForm.RunList.Items.Count]));
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Problem: String;
begin
  Result := True;
  if (CurPageID = wpWelcome) and UpgradeMode and GameRunning() then
  begin
    SuppressibleMsgBox(FmtMessage(CustomMessage('RunningBox'), [CustomMessage('BtnUpdate')]), mbError, MB_OK, IDOK);
    Result := False;
  end
  else if CurPageID = wpSelectDir then
  begin
    Problem := TargetDirProblem(WizardDirValue());
    if Problem <> '' then
    begin
      SuppressibleMsgBox(Problem, mbError, MB_OK, IDOK);
      Result := False;
    end
    else if GameRunning() then
    begin
      SuppressibleMsgBox(FmtMessage(CustomMessage('RunningBox'), [CustomMessage('BtnInstall')]), mbError, MB_OK, IDOK);
      Result := False;
    end;
  end
  else if CurPageID = wpFinished then
    SyncRunList();
end;

{ The hard stop before anything is deleted or copied: also covers a silent
  install and an update, where the folder page is skipped. }
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := TargetDirProblem(WizardDirValue());
  if (Result <> '') and not WizardSilent() then
    SuppressibleMsgBox(Result, mbError, MB_OK, IDOK);
end;

procedure CurInstallProgressChanged(CurProgress, MaxProgress: Integer);
begin
  if MaxProgress > 0 then
  begin
    ProgressFill.Width := (DX({#TrackX1}) - DX({#TrackX0})) * CurProgress div MaxProgress;
    PercentLabel.Caption := IntToStr(CurProgress * 100 div MaxProgress) + ' %';
  end;
  FileLabel.Caption := WizardForm.FilenameLabel.Caption;
  if GetTickCount() - TipTick > TIP_MS then
    ShowTip(TipIndex mod {#TipCount} + 1);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
    FreshInstallDone := True;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  ModDir: String;
begin
  if CurUninstallStep = usPostUninstall then
  begin
    ModDir := ExpandConstant('{app}\Mods\FarCryNGPlus');
    if DirExists(ModDir)
      and (SuppressibleMsgBox(FmtMessage(CustomMessage('RemoveSaves'), [ModDir]),
             mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) = IDYES) then
      DelTree(ModDir, True, True, True);
  end;
end;
