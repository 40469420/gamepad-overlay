param(
    [Parameter(Mandatory)][string]$Stage,
    [Parameter(Mandatory)][string]$Output
)
$ErrorActionPreference = 'Stop'
$stagePath = (Resolve-Path -LiteralPath $Stage).Path
$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$version = (Get-Content -LiteralPath "$stagePath/data/obs-plugins/gamepad-overlay/plugin-version.txt" -Raw).Trim()
if ($version -notmatch '^(\d+\.\d+\.\d+)(?:-[a-zA-Z0-9.-]+)?$') { throw 'Invalid staged plugin version' }
$versionFile = Join-Path ([IO.Path]::GetTempPath()) ("Gamepad-" + [guid]::NewGuid() + '.cs')
try {
    Set-Content -LiteralPath $versionFile -Encoding ASCII -Value @(
        ('[assembly: System.Reflection.AssemblyVersion("' + $Matches[1] + '.0")]')
        ('[assembly: System.Reflection.AssemblyInformationalVersion("' + $version + '")]')
    )
& $csc /nologo /target:winexe /platform:x64 /optimize+ "/out:$outputPath" `
    /reference:System.Windows.Forms.dll `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\xbox.png,xbox.png" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\dualshock4.png,dualshock4.png" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\xbox-inside.png,xbox-inside.png" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\ps-inside.png,ps-inside.png" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\xbox-frost.png,xbox-frost.png" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\ps-frost.png,ps-frost.png" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\lcd-obs.png,lcd-obs.png" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\lcd-xbox.png,lcd-xbox.png" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\lcd-ps.png,lcd-ps.png" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\plugin-version.txt,plugin-version.txt" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\LCD-ART.txt,LCD-ART.txt" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\LICENSE.txt,LICENSE.txt" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\NOTICE.txt,NOTICE.txt" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\SDL-LICENSE.txt,SDL-LICENSE.txt" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\INTERIORS.txt,INTERIORS.txt" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\bad-apple.gif,bad-apple.gif" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\studio.effect,studio.effect" `
    "/resource:$stagePath\data\obs-plugins\gamepad-overlay\fluid.effect,fluid.effect" `
    "/resource:$stagePath\obs-plugins\64bit\gamepad-overlay.dll,gamepad-overlay.dll" `
    $versionFile (Join-Path $PSScriptRoot 'Setup.cs')
if ($LASTEXITCODE) { throw 'Installer compilation failed.' }
} finally {
    Remove-Item -LiteralPath $versionFile -ErrorAction SilentlyContinue
}
