# [INPUT]: 已封装的 Inno Setup 安装程序和隔离的 Windows 桌面。
# [OUTPUT]: 按进程和标题核验设置窗口。记录后台启动、截图和卸载。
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
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class VocoWindow {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr FindWindow(string cls, string title);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern bool IsHungAppWindow(IntPtr h);
    public static bool Matches(uint process, bool visible) {
        var h=FindWindow(null,"Voco");
        uint id;
        return h!=IntPtr.Zero && GetWindowThreadProcessId(h,out id)!=0 && id==process &&
               IsWindowVisible(h)==visible && !IsHungAppWindow(h);
    }
}
'@
foreach ($page in @('first','apps','tts','dictate','voice','models')) {
    $app = if ($page -eq 'first') { Start-Process "$dir\Voco.exe" -PassThru } else { Start-Process "$dir\Voco.exe" -ArgumentList "--tab=$page --model-tab=agents" -PassThru }
    try {
        for ($i=0; $i -lt 30; $i++) {
            Start-Sleep -Milliseconds 500
            $app.Refresh()
            if ($app.HasExited) { throw "App exited $($app.ExitCode)" }
            if ([VocoWindow]::Matches($app.Id,$true) -and (Test-Path "$profile/config.json")) { break }
        }
        Start-Sleep -Seconds 3
        $app.Refresh()
        if (![VocoWindow]::Matches($app.Id,$true)) { throw 'No responsive Voco settings window' }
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
        Write-Host "PASS installed $page, Voco settings"
    } finally {
        if (!$app.HasExited) { Stop-Process -Id $app.Id -Force; $app.WaitForExit() }
    }
}
$app = Start-Process "$dir\Voco.exe" -ArgumentList '--background' -PassThru
try {
    Start-Sleep -Seconds 4
    if (![VocoWindow]::Matches($app.Id,$false)) { throw 'Settings not hidden' }
    $again = Start-Process "$dir\Voco.exe" -PassThru
    if (!$again.WaitForExit(16000)) { throw 'Duplicate process still running' }
    Start-Sleep -Seconds 2
    if (![VocoWindow]::Matches($app.Id,$true)) { throw 'Failed to restore settings' }
    Write-Host 'PASS hidden start and second launch restore'
} finally {
    if (!$app.HasExited) { Stop-Process -Id $app.Id -Force; $app.WaitForExit() }
}
$p = Start-Process "$dir\unins000.exe" -ArgumentList '/VERYSILENT /NORESTART' -Wait -PassThru
if ($p.ExitCode -or (Test-Path "$dir/Voco.exe")) { throw 'Uninstall failed' }
Write-Host 'PASS uninstall'
