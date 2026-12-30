; Copyright 2026 Owlet Records
;
; This file is part of Feathers.
;
; Feathers is free software: you can redistribute it and/or modify it under the terms of the GNU
; General Public License as published by the Free Software Foundation, either version 3 of the
; License, or (at your option) any later version.
;
; This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
; even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
; General Public License for more details.
;
; You should have received a copy of the GNU General Public License along with this program. If not,
; see <https://www.gnu.org/licenses/>.
;
; THE WINDOWS INSTALLER (Inno Setup 6.3 or later). From the repository root:
;
;   iscc /DAppVersion=0.5.1 /DSourceDir=<folder holding CLAP\ and VST3\> /DOutDir=<folder> scripts\windows\feathers.iss
;
; It installs into the per-user plugin folders, the ones install.ps1 uses: the update notice in the editor offers
; install.ps1, and a second set of folders would leave two versions side by side. That also means no administrator
; prompt. Running it with /ALLUSERS installs into C:\Program Files\Common Files instead.
;
; The installer is NOT code-signed, so SmartScreen warns on a downloaded copy: More info > Run anyway.

#ifndef AppVersion
	#error Pass /DAppVersion=x.y.z
#endif
#ifndef SourceDir
	#error Pass /DSourceDir=<folder holding CLAP\ and VST3\>
#endif
#ifndef OutDir
	#define OutDir "."
#endif
#define Root AddBackslash(SourcePath) + "..\.."

[Setup]
; Never change AppId: it is how a newer installer finds and replaces an older one.
AppId=OwletRecords.Feathers
AppName=Feathers
AppVersion={#AppVersion}
AppPublisher=Owlet Records
AppPublisherURL=https://labs.owletrecords.com/feathers/
AppSupportURL=https://github.com/owlet-labs/feathers/issues
; Holds the uninstaller and the licences only; the plugins go to the plugin folders below.
DefaultDirName={autopf}\Feathers
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableWelcomePage=no
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=commandline
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; A DAW that has the plugin open may hold unsaved work, so never offer to close it: a locked file gets Try again.
CloseApplications=no
OutputDir={#OutDir}
OutputBaseFilename=feathers-windows-setup
WizardStyle=modern
UninstallDisplayName=Feathers

[Messages]
WelcomeLabel2=This installs the Feathers synth and the Feathers Chain effects rack.%n%nClose your DAW before you continue: Windows cannot replace a plugin that is in use.%n%nFeathers is a pre-release: before 1.0, a later version may load a saved patch or project differently.

[Types]
Name: "full"; Description: "CLAP and VST3"
Name: "custom"; Description: "Choose formats"; Flags: iscustom

[Components]
Name: "clap"; Description: "CLAP plugins (Bitwig Studio, REAPER, FL Studio)"; Types: full
Name: "vst3"; Description: "VST3 plugins (Ableton Live, Cubase and most others)"; Types: full

[Files]
Source: "{#SourceDir}\CLAP\feathers.clap"; DestDir: "{autocf64}\CLAP"; Components: clap; Flags: ignoreversion
Source: "{#SourceDir}\CLAP\feathers-chain.clap"; DestDir: "{autocf64}\CLAP"; Components: clap; Flags: ignoreversion
Source: "{#SourceDir}\VST3\feathers.vst3"; DestDir: "{autocf64}\VST3"; Components: vst3; Flags: ignoreversion
Source: "{#SourceDir}\VST3\feathers-chain.vst3"; DestDir: "{autocf64}\VST3"; Components: vst3; Flags: ignoreversion
Source: "{#Root}\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "{#Root}\THIRD-PARTY-NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion

[Code]
// The last page names the real folders, which [Messages] cannot: constants are not expanded there.
procedure CurPageChanged(CurPageID: Integer);
begin
	if CurPageID = wpFinished then
	begin
		WizardForm.FinishedLabel.Caption := 'Feathers is installed.' + #13#10#13#10 +
			'Open your DAW and rescan its plugins. If Feathers does not appear, add these folders to the DAW''s plugin paths:' + #13#10#13#10 +
			ExpandConstant('{autocf64}\CLAP') + #13#10 + ExpandConstant('{autocf64}\VST3');
		WizardForm.FinishedLabel.AdjustHeight;
	end;
end;
