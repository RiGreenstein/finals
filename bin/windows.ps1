# Runs on the PC, from bin/deploy-windows. Qt is in ..\qt, from aqtinstall.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$qt = "$(Split-Path $root)\qt\6.8.3\mingw_64\bin"
$env:PATH = "$qt;$(Split-Path $root)\qt\Tools\mingw1310_64\bin;$env:PATH"
function run { & $args[0] @($args | Select-Object -Skip 1); if ($LASTEXITCODE) { throw "$($args[0]) failed" } }
New-Item -ItemType Directory -Force "$root\build\tests" | Out-Null
Set-Location "$root\build\tests"
run qmake "$root\tests\finals_tests.pro"
run mingw32-make -s -j2
$exe = Get-ChildItem -Recurse -Filter finals_tests.exe | Select-Object -First 1
run $exe.FullName -silent
Set-Location "$root\build"
run qmake "$root\finals.pro"
run mingw32-make -s -j2
$to = "$env:LOCALAPPDATA\Programs\Finals"
New-Item -ItemType Directory -Force $to | Out-Null
Copy-Item "$root\build\release\finals.exe" $to -Force
run windeployqt --release --no-translations --qmldir "$root\src" --verbose 0 "$to\finals.exe"
# Qt here is older and reserves more words, so see that the window loads.
$window = Start-Process "$to\finals.exe" -PassThru
Start-Sleep 5
if ($window.HasExited) { throw 'The window did not open' }
$window.Kill()
$link = (New-Object -ComObject WScript.Shell).CreateShortcut("$env:APPDATA\Microsoft\Windows\Start Menu\Programs\Finals.lnk")
$link.TargetPath = "$to\finals.exe"
$link.Save()
# S4U: runs without a stored Windows password, also when nobody is logged in.
$action = New-ScheduledTaskAction -Execute "$to\finals.exe" -Argument 'check'
$trigger = New-ScheduledTaskTrigger -Once -At (Get-Date).AddMinutes(2) -RepetitionInterval (New-TimeSpan -Minutes 10)
$settings = New-ScheduledTaskSettingsSet -StartWhenAvailable -ExecutionTimeLimit (New-TimeSpan -Minutes 10) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
$who = New-ScheduledTaskPrincipal -UserId ([Security.Principal.WindowsIdentity]::GetCurrent().Name) -LogonType S4U -RunLevel Limited
Register-ScheduledTask -TaskName Finals -Action $action -Trigger $trigger -Settings $settings -Principal $who -Force | Out-Null
"Installed in $to"
