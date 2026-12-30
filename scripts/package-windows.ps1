param([Parameter(Mandatory=$true)][string]$Exe,[Parameter(Mandatory=$true)][ValidateSet('mingw','msvc')][string]$Compiler)
$ErrorActionPreference = 'Stop'
function Invoke-Checked { param([string]$Program,[string[]]$Arguments) & $Program @Arguments; if ($LASTEXITCODE -ne 0) { throw "$Program failed: $LASTEXITCODE" } }
$Exe = (Resolve-Path $Exe).Path
$dist = Join-Path $PWD 'dist'
$symbols = Join-Path $PWD 'symbols'
New-Item -ItemType Directory -Force $dist,$symbols | Out-Null
$target = Join-Path $dist 'parent_server.exe'
Copy-Item $Exe $target -Force
if ($Compiler -eq 'mingw') {
 $debug = Join-Path $symbols 'parent_server.debug'
 Invoke-Checked 'objcopy' @('--only-keep-debug',$target,$debug)
 Invoke-Checked 'objcopy' @('--strip-debug',$target)
 Invoke-Checked 'objcopy' @("--add-gnu-debuglink=$debug",$target)
 Invoke-Checked 'python' @('scripts/check-debuglink.py',$target,$debug)
} else {
 $pdb = [IO.Path]::ChangeExtension($Exe,'.pdb')
 if (!(Test-Path $pdb)) { throw 'Missing PDB' }
 Copy-Item $pdb $symbols
}
Invoke-Checked 'windeployqt' @('--release','--compiler-runtime','--skip-plugin-types','tls',$target)
foreach ($file in @('Qt6Core.dll','Qt6Gui.dll','Qt6Network.dll','Qt6Widgets.dll','platforms/qwindows.dll')) { if (!(Test-Path (Join-Path $dist $file))) { throw "Missing $file" } }
Get-ChildItem $dist -Recurse -File | Get-FileHash -Algorithm SHA256 | Export-Csv -NoTypeInformation (Join-Path $PWD 'package-hashes.csv')
