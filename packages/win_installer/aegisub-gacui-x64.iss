#ifndef PayloadDir
  #error PayloadDir must point to the staged GacUI release payload.
#endif
#ifndef PackageVersion
  #error PackageVersion must be a numeric Windows version.
#endif
#ifndef VcRedist
  #error VcRedist must point to the signed Microsoft x64 redistributable.
#endif
#ifndef VcRedistVersion
  #error VcRedistVersion must match the bundled redistributable.
#endif

#define ProductName "Aegisub GacUI"

[Setup]
AppId={{A78B2E13-45EC-4E05-9AC4-3CD1BA8EC962}
AppName={#ProductName}
AppVersion={#PackageVersion}
AppPublisher=Aegisub Team
VersionInfoVersion={#PackageVersion}
DefaultDirName={autopf}\{#ProductName}
UninstallDisplayIcon={app}\AegisubGac.exe
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0
OutputBaseFilename=AegisubGac-{#PackageVersion}-x64-Setup
Compression=lzma2/fast
SolidCompression=yes
CloseApplications=yes
RestartApplications=no
SetupLogging=yes

[Files]
; Put the prerequisite first so PrepareToInstall can extract it without unpacking the payload.
Source: "{#VcRedist}"; DestName: "vc_redist.x64.exe"; Flags: dontcopy
Source: "{#PayloadDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{autoprograms}\{#ProductName}"; Filename: "{app}\AegisubGac.exe"; WorkingDir: "{app}"

[CustomMessages]
VcRedistError=The Microsoft Visual C++ x64 Redistributable could not be installed. See the Setup log for details.

[Code]
const
  VcRuntimeKey = 'Software\Microsoft\VisualStudio\14.0\VC\Runtimes\x64';

var
  VcRestartRequired: Boolean;

function VcRuntimeMeetsMinimum(RootKey: Integer; MinimumVersion: Int64): Boolean;
var
  Installed: Cardinal;
  VersionText: String;
  InstalledVersion: Int64;
begin
  Result := False;
  if not RegQueryDWordValue(RootKey, VcRuntimeKey, 'Installed', Installed) or (Installed <> 1) then
    Exit;
  if not RegQueryStringValue(RootKey, VcRuntimeKey, 'Version', VersionText) then
    Exit;
  if Copy(VersionText, 1, 1) = 'v' then
    Delete(VersionText, 1, 1);
  if StrToVersion(VersionText, InstalledVersion) then
    Result := ComparePackedVersion(InstalledVersion, MinimumVersion) >= 0;
end;

function HasVcRuntime(MinimumVersion: Int64): Boolean;
begin
  Result := VcRuntimeMeetsMinimum(HKLM64, MinimumVersion) or
    VcRuntimeMeetsMinimum(HKLM32, MinimumVersion);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  MinimumVersion: Int64;
  ExitCode: Integer;
begin
  Result := CustomMessage('VcRedistError');
  if not StrToVersion('{#VcRedistVersion}', MinimumVersion) then
    RaiseException('Invalid bundled VC++ Redistributable version');
  if HasVcRuntime(MinimumVersion) then begin
    Log('A sufficient Visual C++ x64 Redistributable is already installed');
    Result := '';
    Exit;
  end;

  ExtractTemporaryFile('vc_redist.x64.exe');
  if not Exec(ExpandConstant('{tmp}\vc_redist.x64.exe'), '/install /quiet /norestart', '',
      SW_HIDE, ewWaitUntilTerminated, ExitCode) then begin
    Log('Could not start the Visual C++ Redistributable: ' + SysErrorMessage(ExitCode));
    Exit;
  end;
  Log('Visual C++ Redistributable exit code: ' + IntToStr(ExitCode));
  case ExitCode of
    0, 1638:
      if HasVcRuntime(MinimumVersion) then
        Result := ''
      else
        Log('The required Visual C++ x64 runtime version was not registered');
    1641, 3010:
      begin
        VcRestartRequired := True;
        Result := '';
      end;
  end;
end;

function NeedRestart: Boolean;
begin
  Result := VcRestartRequired;
end;
