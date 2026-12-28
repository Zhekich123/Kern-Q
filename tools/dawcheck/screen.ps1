# Picture of the whole screen; -Scale 100|125|150 and -Width/-Height change the display first (per-monitor scaling, applied at once)
param([string]$Out, [int]$Scale = 0, [int]$Width = 0, [int]$Height = 0)
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class Disp {
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] public struct DEVMODE {
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmDeviceName;
    public ushort dmSpecVersion, dmDriverVersion, dmSize, dmDriverExtra; public uint dmFields;
    public int dmPositionX, dmPositionY; public uint dmDisplayOrientation, dmDisplayFixedOutput;
    public short dmColor, dmDuplex, dmYResolution, dmTTOption, dmCollate;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmFormName;
    public ushort dmLogPixels; public uint dmBitsPerPel, dmPelsWidth, dmPelsHeight, dmDisplayFlags, dmDisplayFrequency,
      dmICMMethod, dmICMIntent, dmMediaType, dmDitherType, dmReserved1, dmReserved2, dmPanningWidth, dmPanningHeight; }
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern bool EnumDisplaySettingsW(string d, int m, ref DEVMODE dm);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int ChangeDisplaySettingsW(ref DEVMODE dm, int f);
  [DllImport("user32.dll")] public static extern bool SystemParametersInfoW(uint a, int p, IntPtr v, uint f);
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr c);
  [DllImport("user32.dll")] public static extern IntPtr MonitorFromPoint(long p, uint f);
  [DllImport("shcore.dll")] public static extern int GetDpiForMonitor(IntPtr m, int t, out uint x, out uint y);
  public static int Mode(int w, int h) { var d = new DEVMODE(); d.dmSize = (ushort)Marshal.SizeOf(d); EnumDisplaySettingsW(null, -1, ref d);
    d.dmPelsWidth = (uint)w; d.dmPelsHeight = (uint)h; d.dmFields = 0x180000; return ChangeDisplaySettingsW(ref d, 1); }
  public static uint Dpi() { uint x, y; GetDpiForMonitor(MonitorFromPoint(0, 1), 0, out x, out y); return x; }
}
"@
[void][Disp]::SetProcessDpiAwarenessContext([IntPtr](-4))
if ($Width) { "resolution: $([Disp]::Mode($Width, $Height))" }
if ($Scale) {
  # the override counts steps (100, 125, 150, 175 ...) from the scale the system recommends for the display: try them until it fits
  foreach ($s in 0, 1, 2, 3, -1, -2, -3) {
    [void][Disp]::SystemParametersInfoW(0x009F, $s, [IntPtr]::Zero, 1); Start-Sleep -Milliseconds 1500
    if ([Disp]::Dpi() -eq 96 * $Scale / 100) { break }
  }
  "display scale now $([Disp]::Dpi() / 96 * 100) %"
  if ([Disp]::Dpi() -ne 96 * $Scale / 100) { exit 1 }
}
if ($Out) {
  $b = [Windows.Forms.SystemInformation]::VirtualScreen
  $i = New-Object Drawing.Bitmap $b.Width, $b.Height; $g = [Drawing.Graphics]::FromImage($i)
  $g.CopyFromScreen($b.Location, [Drawing.Point]::Empty, $b.Size); $i.Save($Out); "screen $($b.Width) x $($b.Height) saved to $Out"
}
