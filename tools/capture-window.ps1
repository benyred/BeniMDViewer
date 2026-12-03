# mdview の動作確認用：指定プロセスのメインウィンドウを PNG に保存する
# 使い方: .\tools\capture-window.ps1 -procId <PID> -out <保存先.png>
param([int]$procId, [string]$out)
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public class CapW {
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  public struct RECT { public int L, T, R, B; }
}
"@
[CapW]::SetProcessDPIAware() | Out-Null
$p = Get-Process -Id $procId
$h = $p.MainWindowHandle
$r = New-Object CapW+RECT
[CapW]::GetWindowRect($h, [ref]$r) | Out-Null
$bmp = New-Object System.Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$dc = $g.GetHdc()
[CapW]::PrintWindow($h, $dc, 2) | Out-Null   # 2 = PW_RENDERFULLCONTENT
$g.ReleaseHdc($dc)
$bmp.Save($out)
"saved $($bmp.Width)x$($bmp.Height)"
