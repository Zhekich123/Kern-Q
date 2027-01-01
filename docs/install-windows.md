# Installing on Windows 10/11 (x64) - beta

The Windows build is a beta: it is tested automatically, but on few real computers so far. Please report anything odd in
[Issues](https://github.com/Zhekich123/Kern-Q/issues): Windows version, DAW and its version, what you did.

Nothing else needs to be installed (no Visual C++ redistributable).

1. Download `Kern-Q-1.0.4-Windows-x64.zip`. Before unpacking, right-click the file, choose **Properties**, tick **Unblock**
   at the bottom if it is there, and press OK. Then unpack the archive.
2. Quit your DAW.
3. Copy the plug-in for your DAW. Windows asks for administrator permission: these are the standard folders shared by all programs.

   | File | Destination |
   |---|---|
   | `Kern-Q.vst3` (a folder, copy it whole) | `C:\Program Files\Common Files\VST3\` |
   | `Kern-Q.clap` | `C:\Program Files\Common Files\CLAP\` (create the folder if it does not exist) |

   Without administrator rights: `%LOCALAPPDATA%\Programs\Common\VST3\` and `%LOCALAPPDATA%\Programs\Common\CLAP\`.
4. Start your DAW and rescan plug-ins. Kern-Q is listed under **Kernlab**.
   In REAPER: Options > Preferences > Plug-ins > VST (or CLAP) > Re-scan.

## "Windows protected your PC" (SmartScreen)
The plug-in is not signed with a commercial certificate, so Windows or an antivirus may warn about an unknown publisher.
If a SmartScreen window appears, press **More info**, then **Run anyway**. If your DAW does not see the plug-in, unblock the
archive (step 1), unpack it again and replace the files.

To make sure that the download is intact, compare its checksum with the `.sha256` file next to it, in PowerShell:

```
Get-FileHash Kern-Q-1.0.4-Windows-x64.zip
```

## Uninstalling
Delete `C:\Program Files\Common Files\VST3\Kern-Q.vst3` and `C:\Program Files\Common Files\CLAP\Kern-Q.clap`.
