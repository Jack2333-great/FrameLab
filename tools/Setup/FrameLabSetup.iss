#if !Defined(PayloadPath) || !Defined(VcRedistUrl) || !Defined(VcRedistSha256) || !Defined(NoticePath) || !Defined(VcRedistVersion) || !Defined(FrameLabVersion)
  #error Run BuildSetup.ps1 to supply the verified Frame Lab package and Visual C++ runtime.
#endif

[Setup]
AppId=FrameLab.SetupStandalone
AppName=Frame Lab 本地版
AppVersion={#FrameLabVersion}
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0.17763
PrivilegesRequired=lowest
CreateAppDir=no
Uninstallable=no
UpdateUninstallLogAppName=no
DisableProgramGroupPage=yes
DisableDirPage=yes
DisableWelcomePage=no
CloseApplications=no
RestartApplications=no
ArchiveExtraction=full
Compression=lzma2/normal
OutputBaseFilename=FrameLab-{#FrameLabVersion}-Setup-x64
WizardStyle=modern
InfoBeforeFile={#NoticePath}
SetupIconFile=..\..\ui\icons\frame-lab-app.ico

[Languages]
Name: "zh_CN"; MessagesFile: "compiler:Languages\ChineseSimplified.isl"

[Files]
Source: "{#PayloadPath}"; DestName: "FrameLabPackage.zip"; Flags: dontcopy


[Code]
const
  RtssDownload = 'https://ftp.nluug.nl/pub/games/PC/guru3d/afterburner/%5BGuru3D%5D-RTSSSetup737Build28314.zip';
  RtssArchiveHash = '9B084A8CB3E53EC1A673894D0B66E22B16C9FD8785636B020B2D422F3F2A820E';
  RtssDownloadPage = 'https://www.guru3d.com/download/rtss-rivatuner-statistics-server-download/';
  VcRedistDownload = '{#VcRedistUrl}';
  VcRedistHash = '{#VcRedistSha256}';
  VcRuntimeRegistryKey = 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64';

function RtssInstalled: Boolean;
var
  RtssFolder: String;
begin
  // 官方安装器默认安装到 Program Files (x86)。Frame Lab 也能在 64 位 Program Files 使用它。
  RtssFolder := ExpandConstant('{commonpf32}\RivaTuner Statistics Server');
  Result := FileExists(RtssFolder + '\RTSS.exe') and FileExists(RtssFolder + '\RTSSHooks64.dll');
  if not Result then begin
    RtssFolder := ExpandConstant('{commonpf64}\RivaTuner Statistics Server');
    Result := FileExists(RtssFolder + '\RTSS.exe') and FileExists(RtssFolder + '\RTSSHooks64.dll');
  end;
end;

function VcRuntimeInstalled: Boolean;
var
  Installed: Cardinal;
  VersionText: String;
  InstalledVersion, MinVersion: Int64;
begin
  Result := False;
  if not RegQueryDWordValue(HKLM64, VcRuntimeRegistryKey, 'Installed', Installed) or (Installed <> 1) then
    Exit;
  if not RegQueryStringValue(HKLM64, VcRuntimeRegistryKey, 'Version', VersionText) then
    Exit;
  if (Length(VersionText) > 0) and (Lowercase(Copy(VersionText, 1, 1)) = 'v') then
    Delete(VersionText, 1, 1);
  if StrToVersion(VersionText, InstalledVersion) and StrToVersion('{#VcRedistVersion}', MinVersion) then
    Result := ComparePackedVersion(InstalledVersion, MinVersion) >= 0;
end;

function InstallVcRuntime(var NeedsRestart: Boolean): String;
var
  ExitCode: Integer;
begin
  Result := '';
  if VcRuntimeInstalled then begin
    Log('Visual C++ x64 runtime: existing installation.');
    Exit;
  end;
  try
    WizardForm.StatusLabel.Caption := '正在从 Microsoft 下载并校验 Visual C++ 运行库…';
    DownloadTemporaryFile(VcRedistDownload, 'vc_redist.x64.exe', VcRedistHash, nil);
  except
    Result := '无法下载或校验 Visual C++ x64 运行库。' + #13#10 + GetExceptionMessage;
    Exit;
  end;
  if not ShellExec('runas', ExpandConstant('{tmp}\vc_redist.x64.exe'), '/install /passive /norestart',
      ExpandConstant('{tmp}'), SW_SHOWNORMAL, ewWaitUntilTerminated, ExitCode) then begin
    Result := '无法启动微软 Visual C++ x64 运行库安装程序。' + #13#10 + SysErrorMessage(ExitCode);
    Exit;
  end;
  Log('Visual C++ x64 installer exit code: ' + IntToStr(ExitCode));
  if (ExitCode = 3010) or (ExitCode = 1641) then begin
    NeedsRestart := True;
    Result := 'Visual C++ 运行库需要重启。重启后请再次运行 Frame Lab 安装器。';
  end else if not VcRuntimeInstalled then
    Result := 'Visual C++ x64 运行库未安装完成。退出码 ' + IntToStr(ExitCode) + '。';
end;

function InstallRtss: String;
var
  WorkDir, RtssSetup: String;
  ExitCode: Integer;
begin
  Result := '';
  if RtssInstalled then begin
    Log('RTSS prerequisite: existing installation.');
    Exit;
  end;
  if WizardSilent then begin
    Result := '需要先安装 RTSS。请以交互方式运行本安装器以确认 RTSS 的安装。' + #13#10 + RtssDownloadPage;
    Exit;
  end;

  try
    WizardForm.StatusLabel.Caption := '正在从 Guru3D 分发源下载并校验 RTSS…';
    DownloadTemporaryFile(RtssDownload, 'FrameLab-Guru3D-RTSS.zip', RtssArchiveHash, nil);
    WorkDir := ExpandConstant('{tmp}\RtssVendor');
    ForceDirectories(WorkDir);
    ExtractArchive(ExpandConstant('{tmp}\FrameLab-Guru3D-RTSS.zip'), WorkDir, '', True, nil);
  except
    Result := '无法下载、校验或解压 RTSS。请检查网络后重试，或从官方页面安装 RTSS 后再运行 Frame Lab 安装器。' + #13#10 +
      GetExceptionMessage + #13#10 + RtssDownloadPage;
    Exit;
  end;
  RtssSetup := WorkDir + '\RTSSSetup737.exe';
  if not FileExists(RtssSetup) then begin
    Result := '官方归档中没有找到 RTSS 安装程序。' + #13#10 + RtssDownloadPage;
    Exit;
  end;
  if not ShellExec('runas', RtssSetup, '', WorkDir, SW_SHOWNORMAL, ewWaitUntilTerminated, ExitCode) then begin
    Result := '无法打开 RTSS 官方安装程序。' + #13#10 + SysErrorMessage(ExitCode);
    Exit;
  end;
  Log('RTSS installer exit code: ' + IntToStr(ExitCode));
  if (ExitCode <> 0) or not RtssInstalled then
    Result := 'RTSS 未安装完成。请完成官方安装并使用默认 Program Files 安装位置，再重新运行 Frame Lab 安装器。' + #13#10 + RtssDownloadPage;
end;

function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo, MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: String): String;
begin
  Result := 'Frame Lab · Windows x64' + NewLine + NewLine + '安装会检查 Visual C++ 运行库和 RTSS。' + NewLine;
  if RtssInstalled then
    Result := Result + '已检测到 RTSS，将直接使用当前安装。'
  else
    Result := Result + 'RTSS 是游戏内悬浮窗的必需组件。安装器将从 Guru3D 分发源下载原版，并打开 RTSS 安装程序。';
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  StageDir, PermissionHost: String;
  ExitCode: Integer;
begin
  try
    Result := InstallVcRuntime(NeedsRestart);
    if Result <> '' then Exit;
    Result := InstallRtss;
    if Result <> '' then Exit;
    if not RtssInstalled then begin
      Result := '未检测到 RTSS。请先完成 RTSS 安装。';
      Exit;
    end;

    WizardForm.StatusLabel.Caption := '正在校验并安装 Frame Lab…';
    StageDir := ExpandConstant('{tmp}\FrameLabPackage');
    ForceDirectories(StageDir);
    ExtractTemporaryFile('FrameLabPackage.zip');
    ExtractArchive(ExpandConstant('{tmp}\FrameLabPackage.zip'), StageDir, '', True, nil);
    PermissionHost := StageDir + '\FrameLabPermissionHost.exe';
    if not Exec(PermissionHost, '--verify-package', StageDir, SW_HIDE, ewWaitUntilTerminated, ExitCode) or (ExitCode <> 0) then begin
      Result := 'Frame Lab 发布包完整性校验失败。请重新下载安装器。';
      Exit;
    end;
    Log('Frame Lab package verification passed.');
    if not Exec(PermissionHost, '--launch', StageDir, SW_SHOWNORMAL, ewWaitUntilTerminated, ExitCode) or (ExitCode <> 0) then begin
      Result := 'Frame Lab 未安装完成。请使用当前管理员账户完成 Windows 授权后重试。';
      Exit;
    end;
    Log('Frame Lab authorized launch succeeded.');
  except
    Result := 'Frame Lab 安装无法继续。' + #13#10 + GetExceptionMessage;
  end;
end;
