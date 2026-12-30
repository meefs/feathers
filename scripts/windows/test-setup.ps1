# Copyright © 2026 Owlet Records
#
# This file is part of Feathers.
#
# Feathers is free software: you can redistribute it and/or modify it under the terms of the GNU
# General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
# even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License along with this program. If not,
# see <https://www.gnu.org/licenses/>.
#
# Compile the Windows setup program, then install and uninstall it for real in THIS account. Meant for CI:
#
#   scripts\windows\test-setup.ps1 -SourceDir <folder holding CLAP\ and VST3\> -Version 0.5.1 -OutDir <folder>
param(
	[Parameter(Mandatory)] [string] $SourceDir,
	[Parameter(Mandatory)] [string] $Version,
	[Parameter(Mandatory)] [string] $OutDir
)
$ErrorActionPreference = 'Stop'
$SourceDir = (Resolve-Path $SourceDir).Path
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path

$iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
if (-not (Test-Path $iscc)) { choco install -y --no-progress innosetup }
& $iscc "/DAppVersion=$Version" "/DSourceDir=$SourceDir" "/DOutDir=$OutDir" "$PSScriptRoot\feathers.iss"
if ($LASTEXITCODE -ne 0) { throw "ISCC failed ($LASTEXITCODE)" }

$quiet = '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART'
$common = "$env:LOCALAPPDATA\Programs\Common"
$files = 'CLAP\feathers.clap', 'CLAP\feathers-chain.clap', 'VST3\feathers.vst3', 'VST3\feathers-chain.vst3'
$log = Join-Path $env:TEMP 'feathers-setup.log'
$p = Start-Process -Wait -PassThru "$OutDir\feathers-windows-setup.exe" -ArgumentList ($quiet + '/CURRENTUSER' + "/LOG=`"$log`"")
if ($p.ExitCode -ne 0) { Get-Content $log; throw "setup failed ($($p.ExitCode))" }
foreach ($f in $files) {
	if ((Get-FileHash "$common\$f").Hash -ne (Get-FileHash "$SourceDir\$f").Hash) { throw "$common\$f is not this build" }
	Write-Host "ok  $common\$f"
}
$p = Start-Process -Wait -PassThru "$env:LOCALAPPDATA\Programs\Feathers\unins000.exe" -ArgumentList $quiet
if ($p.ExitCode -ne 0) { throw "uninstall failed ($($p.ExitCode))" }
foreach ($f in $files) { if (Test-Path "$common\$f") { throw "$f was left behind" } }
Write-Host 'ok  uninstalled'
