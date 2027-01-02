; [INPUT]: 使用 staging 中已通过验证的 x64 发行文件。
; [OUTPUT]: 生成按用户安装的 Voco 安装程序和卸载入口。
; [POS]: 增量包安装前复核本机模型和词表。升级移除旧许可路径。卸载保留听写数据。
; [PROTOCOL]: Update this header on change, then check AGENTS.md
[Setup]
AppId=ai.qiaomu.voco
AppName=Voco
AppVersion=1.1.4
AppPublisher=Qiaomu
AppPublisherURL=https://voco.qiaomu.ai/
DefaultDirName={localappdata}\Programs\Voco
DefaultGroupName=Voco
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir=..\build\win\release
#ifdef Patch
OutputBaseFilename=Voco-1.1.4-windows-x64-patch
#else
OutputBaseFilename=Voco-1.1.4-windows-x64
#endif
SetupIconFile=..\assets\Voco.ico
UninstallDisplayIcon={app}\Voco.exe
Compression=lzma2/fast
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no
[InstallDelete]
; 旧版安装器写入此文件。新包用 Upstream-MIT.txt 保留相同许可。
Type: files; Name: "{app}\Notices\Talpo.txt"; Check: FileExists(ExpandConstant('{app}\Voco.exe'))
[Files]
#ifdef Patch
Source: "..\build\win\staging\*"; DestDir: "{app}"; Excludes: "\model.int8.onnx,\tokens.txt"; Flags: ignoreversion recursesubdirs
#else
Source: "..\build\win\staging\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs
#endif
[Icons]
Name: "{group}\Voco"; Filename: "{app}\Voco.exe"
Name: "{autodesktop}\Voco"; Filename: "{app}\Voco.exe"
[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueName: "Voco"; Flags: dontcreatekey uninsdeletevalue
[Run]
Filename: "{app}\Voco.exe"; Description: "Launch Voco"; Flags: nowait postinstall skipifsilent
Filename: "{app}\Voco.exe"; Flags: nowait skipifnotsilent; Check: ShouldReopen

[Code]
function ShouldReopen: Boolean;
begin
  Result := ExpandConstant('{param:VOCOSTART|0}') = '1';
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if ExpandConstant('{param:VOCOUPDATE|0}') = '1' then Sleep(1500);
#ifdef Patch
  Result := '请在原安装目录升级。若模型已变化，请下载完整安装包。';
  if not FileExists(ExpandConstant('{app}\Voco.exe')) then Exit;
  if not FileExists(ExpandConstant('{app}\model.int8.onnx')) then Exit;
  if not FileExists(ExpandConstant('{app}\tokens.txt')) then Exit;
  if CompareText(GetSHA256OfFile(ExpandConstant('{app}\model.int8.onnx')), 'c71f0ce00bec95b07744e116345e33d8cbbe08cef896382cf907bf4b51a2cd51') <> 0 then Exit;
  if CompareText(GetSHA256OfFile(ExpandConstant('{app}\tokens.txt')), 'f449eb28dc567533d7fa59be34e2abca8784f771850c78a47fb731a31429a1dc') <> 0 then Exit;
  Result := '';
#endif
end;
