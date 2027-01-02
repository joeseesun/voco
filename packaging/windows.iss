; [INPUT]: 使用 staging 中已通过验证的 x64 发行文件。
; [OUTPUT]: 生成按用户安装的 Voco 安装程序和卸载入口。
; [POS]: 模型随程序更新。卸载不删除用户听写数据。
; [PROTOCOL]: Update this header on change, then check AGENTS.md
[Setup]
AppId=ai.qiaomu.voco
AppName=Voco
AppVersion=1.1.2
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
OutputBaseFilename=Voco-1.1.2-windows-x64
SetupIconFile=..\assets\Voco.ico
UninstallDisplayIcon={app}\Voco.exe
Compression=lzma2/fast
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no
[Files]
Source: "..\build\win\staging\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs
[Icons]
Name: "{group}\Voco"; Filename: "{app}\Voco.exe"
Name: "{autodesktop}\Voco"; Filename: "{app}\Voco.exe"
[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueName: "Voco"; Flags: dontcreatekey uninsdeletevalue
[Run]
Filename: "{app}\Voco.exe"; Description: "Launch Voco"; Flags: nowait postinstall skipifsilent
