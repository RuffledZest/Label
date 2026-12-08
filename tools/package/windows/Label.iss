; Label's Windows installer (Inno Setup 6). tools/package/windows-installer.ps1 stages the files and
; passes the values below (from product.json); run that script, not ISCC on this file by hand.
;
; Per-user by default (no admin prompt): Label goes to %LOCALAPPDATA%\Programs\Label, the optional
; Label Vocal plugin to the per-user plugin folders the VST3 and CLAP specs define
; (%LOCALAPPDATA%\Programs\Common\VST3 and ...\CLAP). Installing for all users (the dialog offers it)
; uses Program Files and Common Files instead. Uninstalling leaves songs, settings and voices alone.

#ifndef AppVersion
  #error Run tools/package/windows-installer.ps1, which defines AppName, AppVersion and the rest.
#endif

[Setup]
; Never change AppId: Windows recognises upgrades and the uninstaller by it.
AppId={{62BE0211-AE61-48C5-A4BB-8316CAD602B1}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}/issues
AppUpdatesURL={#AppURL}/releases
VersionInfoVersion={#AppVersion}
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Windows 10 1809 or newer (WebView2 and the C++ runtime's floor).
MinVersion=10.0.17763
OutputDir={#OutputDir}
OutputBaseFilename={#AppName}-{#AppVersion}-Windows-Setup
SetupIconFile={#IconFile}
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
; A running Label is asked to close (Windows' Restart Manager) before its files are replaced.
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

#if HasPlugin
[Types]
Name: "full"; Description: "{#AppName} and the {#AppName} Vocal plugin"
Name: "app"; Description: "{#AppName} only"
Name: "custom"; Description: "Choose"; Flags: iscustom

[Components]
Name: "app"; Description: "{#AppName}"; Types: full app custom; Flags: fixed
Name: "plugin"; Description: "{#AppName} Vocal plugin (VST3 and CLAP), to sing in other DAWs"; Types: full
#endif

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Flags: unchecked

[Files]
#if HasPlugin
Source: "{#Stage}\app\*"; DestDir: "{app}"; Components: app; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Stage}\plugin\VST3\*"; DestDir: "{code:PluginRoot}\VST3"; Components: plugin; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Stage}\plugin\CLAP\*"; DestDir: "{code:PluginRoot}\CLAP"; Components: plugin; Flags: ignoreversion recursesubdirs createallsubdirs
; The plugin runs inside other programs, which need Microsoft's C++ runtime installed on Windows
; (Label itself carries its own copy). Only unpacked, and run, when it's missing or older.
Source: "{#Stage}\redist\vc_redist.x64.exe"; DestDir: "{tmp}"; Components: plugin; Flags: deleteafterinstall; Check: NeedsVCRuntime
#else
Source: "{#Stage}\app\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
#endif

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
; Needs admin: Windows asks. Skipping it only affects the plugin, not Label.
#if HasPlugin
Filename: "{tmp}\vc_redist.x64.exe"; Parameters: "/install /passive /norestart"; Verb: "runas"; StatusMsg: "Installing Microsoft's C++ runtime for the {#AppName} Vocal plugin..."; Components: plugin; Check: NeedsVCRuntime; Flags: shellexec waituntilterminated skipifdoesntexist
#endif
Filename: "{app}\{#AppExe}"; Description: "Open {#AppName}"; Flags: nowait postinstall skipifsilent

[Code]
// Per-user installs put the plugin in the user's own plugin folders; all-users installs in Common Files.
function PluginRoot(Param: String): String;
begin
  if IsAdminInstallMode then
    Result := ExpandConstant('{commoncf64}')
  else
    Result := ExpandConstant('{localappdata}\Programs\Common');
end;

// Microsoft's C++ runtime (x64), at least the version Label was built with.
function NeedsVCRuntime: Boolean;
var
  installed, major, minor, bld: Cardinal;
  key: String;
begin
  key := 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64';
  Result := True;
  if RegQueryDWordValue(HKLM64, key, 'Installed', installed) and (installed = 1)
     and RegQueryDWordValue(HKLM64, key, 'Major', major)
     and RegQueryDWordValue(HKLM64, key, 'Minor', minor)
     and RegQueryDWordValue(HKLM64, key, 'Bld', bld) then
    Result := (major < {#CrtMajor}) or ((major = {#CrtMajor}) and ((minor < {#CrtMinor}) or ((minor = {#CrtMinor}) and (bld < {#CrtBuild}))));
end;

// Microsoft Edge WebView2 draws Label's window. Windows 11 has it; most Windows 10 PCs get it
// with Edge. Label never downloads anything itself, so if it's missing we say where to get it.
function HasWebView2: Boolean;
var
  version: String;
  key: String;
begin
  key := 'SOFTWARE\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}';
  Result := (RegQueryStringValue(HKLM32, key, 'pv', version) and (version <> '') and (version <> '0.0.0.0'))
         or (RegQueryStringValue(HKCU, key, 'pv', version) and (version <> '') and (version <> '0.0.0.0'));
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if (CurStep = ssPostInstall) and not HasWebView2 and not WizardSilent then
    MsgBox('{#AppName} needs Microsoft Edge WebView2 Runtime, which this PC doesn''t seem to have.' + #13#10#13#10 +
           'Get the "Evergreen Bootstrapper" from Microsoft:' + #13#10 +
           'https://developer.microsoft.com/microsoft-edge/webview2/', mbInformation, MB_OK);
end;
