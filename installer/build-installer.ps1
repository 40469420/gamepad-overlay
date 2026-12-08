param(
    [Parameter(Mandatory)][string]$Stage,
    [Parameter(Mandatory)][string]$Output
)
$ErrorActionPreference = 'Stop'
$stagePath = (Resolve-Path -LiteralPath $Stage).Path
$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
& $csc /nologo /target:winexe /platform:x64 /optimize+ "/out:$outputPath" `
    /reference:System.Windows.Forms.dll `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\xbox.png,xbox.png" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\dualshock4.png,dualshock4.png" `
    "/resource:$stagePath\obs-plugins\64bit\gamepad-overlay.dll,gamepad-overlay.dll" `
    (Join-Path $PSScriptRoot 'Setup.cs')
if ($LASTEXITCODE) { throw 'Installer compilation failed.' }
