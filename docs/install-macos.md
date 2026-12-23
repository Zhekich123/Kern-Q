# Installing on macOS (11 Big Sur or later, Apple Silicon and Intel)

No administrator rights needed. One download works on every Mac: the plug-in is a universal build.

1. Download and unzip `Kern-Q-1.0.1-macOS.zip`.
2. Quit your DAW.
3. In Finder choose **Go → Go to Folder…** (Shift+Cmd+G), paste the path and copy the file there:

   | File | Destination | For |
   |---|---|---|
   | `Kern-Q.component` | `~/Library/Audio/Plug-Ins/Components/` | Audio Unit: Logic Pro, GarageBand, MainStage |
   | `Kern-Q.vst3` | `~/Library/Audio/Plug-Ins/VST3/` | VST3: Ableton Live, Cubase, Studio One, REAPER, Bitwig and others |
   | `Kern-Q.clap` | `~/Library/Audio/Plug-Ins/CLAP/` | CLAP: Bitwig, REAPER and others |

   Create the folder if it does not exist. Replace any older version. You only need the formats your DAW uses.
4. **Remove the quarantine flag.** The plug-in is not notarized by Apple, so macOS blocks it when the archive came from
   the internet, a messenger or AirDrop. Open Applications → Utilities → **Terminal** and run:

   ```
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/Kern-Q.component
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Kern-Q.vst3
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/CLAP/Kern-Q.clap
   ```
5. Start your DAW. The plug-in is listed under manufacturer **Kernlab**, name **Kern-Q**.

## If Logic does not show the plug-in
- Logic Pro → Settings → **Plug-in Manager** → select Kern-Q → **Reset & Rescan Selection**.
- Or check it in Terminal: `auval -v aufx Krnq Acln` should end with "AU VALIDATION SUCCEEDED".

## Uninstalling
Delete `Kern-Q.component`, `Kern-Q.vst3` and `Kern-Q.clap` from the same folders.
