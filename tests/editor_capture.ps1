param([long]$Handle, [string]$OutputPath)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class EditorCapture {
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hwnd, out RECT rectangle);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hwnd, IntPtr hdc, uint flags);
}
"@
$rect = New-Object EditorCapture+RECT
if (![EditorCapture]::GetClientRect([IntPtr]$Handle, [ref]$rect)) { throw 'Missing editor window' }
$image = [Drawing.Bitmap]::new($rect.Right, $rect.Bottom)
$graphics = [Drawing.Graphics]::FromImage($image)
try {
    $dc = $graphics.GetHdc()
    try {
        if (![EditorCapture]::PrintWindow([IntPtr]$Handle, $dc, 3)) { throw 'Window capture failed' }
    } finally { $graphics.ReleaseHdc($dc) }
    $image.Save($OutputPath, [Drawing.Imaging.ImageFormat]::Png)
} finally {
    $graphics.Dispose()
    $image.Dispose()
}
