; builds WcapEnhanced-Setup.exe (Inno Setup 6.3 or newer), 1make.cmd runs it
[Setup]
AppId=WcapEnhanced
AppName=Wcap Enhanced
AppPublisher=YarreYT (H2O)
AppVersion={#GetDateTimeString('yyyy.mm.dd', '', '')}
DefaultDirName={autopf}\wcap
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern
SetupIconFile=wcap1.ico
ShowLanguageDialog=yes
DisableWelcomePage=yes
DisableReadyPage=yes
OutputDir=.
OutputBaseFilename=WcapEnhanced-Setup
UninstallDisplayIcon={app}\wcap-x64.exe

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"; InfoBeforeFile: "info_en.txt"
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"; InfoBeforeFile: "info_ru.txt"

[CustomMessages]
en.PresentMon=Install PresentMon (frame time logs of games, for diagnostics)
ru.PresentMon=Установить PresentMon (логи времени кадров игр, для диагностики)
en.ReadInfo=I have read the instructions
ru.ReadInfo=Инструкция прочитана
en.Failed=Wcap Enhanced was not installed correctly, see the message of the console window.
ru.Failed=Wcap Enhanced установлен с ошибкой, смотрите сообщение в окне консоли.

[Tasks]
Name: "presentmon"; Description: "{cm:PresentMon}"; Flags: unchecked

[Files]
; unpacked to a temporary folder, install_uia.cmd puts them in place and signs the exe
Source: "build\wcap-x64-uia.exe"; DestDir: "{tmp}"; Flags: ignoreversion
Source: "install_uia.cmd"; DestDir: "{tmp}"; Flags: ignoreversion
Source: "build\wcap_dx11*.dll"; DestDir: "{tmp}"; Flags: ignoreversion
Source: "build\wcap_dx11*.exe"; DestDir: "{tmp}"; Flags: ignoreversion
Source: "build\layer\wcap_layer.dll"; DestDir: "{tmp}\layer"; Flags: ignoreversion
Source: "build\layer\wcap_layer.json"; DestDir: "{tmp}\layer"; Flags: ignoreversion
Source: "build\layer32\wcap_layer.dll"; DestDir: "{tmp}\layer32"; Flags: ignoreversion
Source: "build\layer32\wcap_layer.json"; DestDir: "{tmp}\layer32"; Flags: ignoreversion
Source: "PresentMon\PresentMon*.exe"; DestDir: "{tmp}\PresentMon"; Flags: ignoreversion skipifsourcedoesntexist; Tasks: presentmon
; stay with the program
Source: "uninstall_uia.cmd"; DestDir: "{app}"; Flags: ignoreversion
Source: "LICENSE.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "dll_sources\minhook\LICENSE.txt"; DestDir: "{app}"; DestName: "LICENSE_MinHook.txt"; Flags: ignoreversion
Source: "README.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Wcap Enhanced"; Filename: "{app}\wcap-x64.exe"

[Run]
Filename: "{app}\wcap-x64.exe"; Description: "{cm:LaunchProgram,Wcap Enhanced}"; Flags: postinstall shellexec runasoriginaluser nowait skipifsilent

[UninstallRun]
Filename: "{cmd}"; Parameters: "/c """"{app}\uninstall_uia.cmd"" /setup"""; Flags: waituntilterminated; RunOnceId: "uia"

[Code]
var
  ReadBox: TNewCheckBox;

procedure ReadBoxClick(Sender: TObject);
begin
  WizardForm.NextButton.Enabled := ReadBox.Checked;
end;

procedure InitializeWizard;
begin
  ReadBox := TNewCheckBox.Create(WizardForm);
  ReadBox.Parent := WizardForm.InfoBeforePage;
  ReadBox.Caption := CustomMessage('ReadInfo');
  ReadBox.Height := ScaleY(20);
  ReadBox.Width := WizardForm.InfoBeforeMemo.Width;
  ReadBox.Left := WizardForm.InfoBeforeMemo.Left;
  WizardForm.InfoBeforeMemo.Height := WizardForm.InfoBeforeMemo.Height - ScaleY(28);
  ReadBox.Top := WizardForm.InfoBeforeMemo.Top + WizardForm.InfoBeforeMemo.Height + ScaleY(8);
  ReadBox.OnClick := @ReadBoxClick;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if CurPageID = wpInfoBefore then
    WizardForm.NextButton.Enabled := ReadBox.Checked;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Code: Integer;
begin
  if CurStep = ssPostInstall then
    if not Exec(ExpandConstant('{cmd}'), ExpandConstant('/c ""{tmp}\install_uia.cmd" /setup"'), '', SW_SHOW, ewWaitUntilTerminated, Code) or (Code <> 0) then
      MsgBox(CustomMessage('Failed'), mbError, MB_OK);
end;
