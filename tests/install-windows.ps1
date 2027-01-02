# [INPUT]: 已封装的 Inno Setup 安装程序和隔离的 Windows 桌面。
# [OUTPUT]: 安装、首次启动、截图、重新启动和卸载的验收记录。
# [POS]: 仅在隔离的持续集成主机上运行。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
param([string]$Installer, [string]$Build)
$ErrorActionPreference = 'Stop'
if (!$env:GITHUB_ACTIONS) { throw 'Test runner required' }
$dir = "$Build\安装测试"
$profile = "$env:LOCALAPPDATA\Voco"
if (Test-Path $profile) { throw 'Profile already exists' }
$p = Start-Process $Installer -ArgumentList "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /DIR=`"$dir`"" -Wait -PassThru
if ($p.ExitCode) { throw "Installer exit $($p.ExitCode)" }
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
foreach ($page in @('first','apps','tts','dictate','voice','models')) {
    $app = if ($page -eq 'first') { Start-Process "$dir\Voco.exe" -PassThru } else { Start-Process "$dir\Voco.exe" -ArgumentList "--tab=$page --model-tab=agents" -PassThru }
    try {
        for ($i=0; $i -lt 30; $i++) {
            Start-Sleep -Milliseconds 500
            $app.Refresh()
            if ($app.HasExited) { throw "App exited $($app.ExitCode)" }
            if ($app.MainWindowHandle -and (Test-Path "$profile/config.json")) { break }
        }
        Start-Sleep -Seconds 3
        $app.Refresh()
        if (!$app.MainWindowHandle -or !$app.Responding) { throw 'No responsive Voco settings window' }
        $cfg = Get-Content "$profile/config.json" -Raw | ConvertFrom-Json
        if ($cfg.tts_engine -ne 'windows' -or $cfg.read_hotkey -ne 'Alt + R') { throw 'Unexpected voice defaults' }
        if ($cfg.hotkey_trigger -ne 'right_control' -or $cfg.asr_mode -ne 'local') { throw 'Bad first run defaults' }
        $r = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
        $bitmap = New-Object System.Drawing.Bitmap($r.Width,$r.Height)
        $g = [Drawing.Graphics]::FromImage($bitmap)
        $g.CopyFromScreen($r.Location,[Drawing.Point]::Empty,$r.Size)
        $bitmap.Save("$Build/$page.png",[Drawing.Imaging.ImageFormat]::Png)
        $g.Dispose()
        $bitmap.Dispose()
        Write-Host "PASS installed $page, $($app.MainWindowTitle)"
    } finally {
        if (!$app.HasExited) { Stop-Process -Id $app.Id -Force; $app.WaitForExit() }
    }
}
$p = Start-Process "$dir\unins000.exe" -ArgumentList '/VERYSILENT /NORESTART' -Wait -PassThru
if ($p.ExitCode -or (Test-Path "$dir/Voco.exe")) { throw 'Uninstall failed' }
Write-Host 'PASS uninstall'
