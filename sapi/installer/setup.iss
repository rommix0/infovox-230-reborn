; setup.iss: the installer of a SAPI 5 engine and its voice manager.
; The same script for every engine and for both installer editions:
;   - Inno Setup 6 builds the normal installer (Windows 7 and later);
;   - Inno Setup 5.6.1 builds the edition for Windows XP and Vista.
; build_installer.sh passes the names (see engine.conf):
;   ProductName, Version, AppGuid, DllName, ManagerName, RegKey, SetupName, RepoUrl,
;   and IvxData when the engine has language files to install.
;
; What it installs:
;   {app}\x86\<DllName>.dll      the 32-bit engine, registered for 32-bit programs
;   {app}\x64\<DllName>.dll      the 64-bit engine (64-bit Windows only)
;   {app}\<ManagerName>.exe      the voice manager (64-bit on 64-bit Windows)
;   {app}\ivx22, {app}\ivx112    language files (Infovox only)
; Registering a DLL writes its class and its stock voices into the system's voice
; list; removing the program takes all of that out again.

#ifndef ProductName
  #error Run build_installer.sh, which passes the names.
#endif

[Setup]
AppId={{{#AppGuid}}
AppName={#ProductName}
AppVersion={#Version}
AppVerName={#ProductName} {#Version}
AppPublisherURL={#RepoUrl}
AppSupportURL={#RepoUrl}
DefaultDirName={pf}\{#ProductName}
DefaultGroupName={#ProductName}
DisableProgramGroupPage=yes
DisableReadyPage=no
AllowNoIcons=yes
OutputDir=out
OutputBaseFilename={#SetupName}
Compression=lzma2
SolidCompression=yes
PrivilegesRequired=admin
; never close a screen reader to replace a file: a file in use is replaced at the next start
CloseApplications=no
UninstallDisplayName={#ProductName} {#Version} (SAPI 5 voices)
VersionInfoVersion={#Version}.0
VersionInfoDescription={#ProductName} SAPI 5 voices setup
#if VER >= EncodeVer(6,3,0)
ArchitecturesInstallIn64BitMode=x64compatible
#else
ArchitecturesInstallIn64BitMode=x64
#endif
#if VER < EncodeVer(6,0,0)
; the edition for Windows XP (Service Pack 2 or later) and Vista
MinVersion=5.1sp2
#endif

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Files]
Source: "..\build\x86\{#DllName}.dll"; DestDir: "{app}\x86"; Flags: ignoreversion regserver 32bit restartreplace uninsrestartdelete
Source: "..\build\x64\{#DllName}.dll"; DestDir: "{app}\x64"; Flags: ignoreversion regserver 64bit restartreplace uninsrestartdelete; Check: Is64BitInstallMode
Source: "..\build\x64\{#ManagerName}.exe"; DestDir: "{app}"; Flags: ignoreversion; Check: Is64BitInstallMode
Source: "..\build\x86\{#ManagerName}.exe"; DestDir: "{app}"; Flags: ignoreversion; Check: not Is64BitInstallMode
#ifdef IvxData
Source: "..\..\ivx22\*.ivx"; DestDir: "{app}\ivx22"; Flags: ignoreversion
Source: "..\..\bin\*.ivx"; DestDir: "{app}\ivx112"; Flags: ignoreversion
#endif
Source: "readme.txt"; DestDir: "{app}"; DestName: "Read me.txt"; Flags: ignoreversion
Source: "..\COPYING"; DestDir: "{app}"; DestName: "License.txt"; Flags: ignoreversion

[Icons]
Name: "{group}\{#ProductName} Voice Manager"; Filename: "{app}\{#ManagerName}.exe"
Name: "{group}\Read me"; Filename: "{app}\Read me.txt"
Name: "{group}\Uninstall {#ProductName}"; Filename: "{uninstallexe}"

[Registry]
; the list of stock voices the user took out of the voice list goes with the program
Root: HKLM32; Subkey: "{#RegKey}"; Flags: uninsdeletekey dontcreatekey
Root: HKLM64; Subkey: "{#RegKey}"; Flags: uninsdeletekey dontcreatekey; Check: IsWin64

[Run]
Filename: "{app}\{#ManagerName}.exe"; Description: "Open the {#ProductName} Voice Manager"; Flags: postinstall nowait skipifsilent unchecked runasoriginaluser
Filename: "{app}\Read me.txt"; Description: "Open the read me file"; Flags: postinstall shellexec nowait skipifsilent unchecked runasoriginaluser
