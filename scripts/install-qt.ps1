param([Parameter(Mandatory=$true)][string]$Arch,[ValidateSet('mingw','msvc')][string]$Compiler,[ValidatePattern('^6\.11\.\d+$')][string]$QtVersion='6.11.2')
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force logs | Out-Null
$log = Join-Path $PWD 'logs/sdk.txt'
$root = Join-Path $env:RUNNER_TEMP 'qpc-qt'
function Invoke-Aqt([string[]]$Arguments) {
  & python -m aqt @Arguments 2>&1 | Tee-Object -FilePath $log -Append | Out-Host
  return $LASTEXITCODE
}
python -m pip install -r scripts/ci-requirements-qt.txt 2>&1 | Tee-Object -FilePath $log -Append
if ($LASTEXITCODE) { throw 'pip failed' }
python --version 2>&1 | Tee-Object -FilePath $log -Append
# Не используем --spec/--latest-version: запрашиваем конкретную версию.
$installed = @(Get-ChildItem (Join-Path $root $QtVersion) -Recurse -Filter qmake.exe -ErrorAction SilentlyContinue).Count -eq 1
foreach ($base in @('https://download.qt.io','https://ftp.fau.de/qtproject')) {
  if ($installed) { break }
  "Trying $base" | Add-Content $log
  # Диагностика списка архитектур; установка не зависит от результата запроса.
  $null = Invoke-Aqt @('list-qt','windows','desktop','--arch',$QtVersion)
  if ((Invoke-Aqt @('install-qt','windows','desktop',$QtVersion,$Arch,'--outputdir',$root,'--base',$base)) -eq 0) { $installed = $true; break }
  if (Test-Path (Join-Path $root $QtVersion)) { Remove-Item -Recurse -Force (Join-Path $root $QtVersion) }
}
if (!$installed) { throw "Qt $QtVersion SDK unavailable; see logs/sdk.txt" }
$qmake = @(Get-ChildItem (Join-Path $root $QtVersion) -Recurse -Filter qmake.exe)
if ($qmake.Count -ne 1) { throw 'Expected exactly one qmake' }
$bin = $qmake[0].Directory.FullName
$qt = $qmake[0].Directory.Parent.FullName
$version = & $qmake[0].FullName -query QT_VERSION
if ($LASTEXITCODE -or $version -ne $QtVersion) { throw 'Unexpected Qt version' }
if ($Compiler -eq 'mingw') {
  # Идентификатор инструментария необходимо подтвердить по метаданным SDK.
  # Версия инструментария задаётся явно; не подбираем ABI наугад.
  $tool = $env:QPC_MINGW_TOOL
  if (!$tool) { $tool = 'tools_mingw1310' }
  $gcc = Get-ChildItem (Join-Path $root 'Tools') -Recurse -Filter g++.exe -ErrorAction SilentlyContinue
  if (!$gcc) {
    if ((Invoke-Aqt @('install-tool','windows','desktop',$tool,'--outputdir',$root)) -ne 0) { throw 'MinGW tool installation failed' }
  }
}
"QT_ROOT_DIR=$qt" >> $env:GITHUB_ENV
"CMAKE_PREFIX_PATH=$qt" >> $env:GITHUB_ENV
$bin >> $env:GITHUB_PATH
