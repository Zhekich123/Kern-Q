# Installing on Linux (x86_64)

The build targets glibc 2.28 or later (Ubuntu 18.10, Debian 10, Fedora 29, RHEL/Rocky/Alma 8 and newer). No root rights needed.

1. Download and unzip `Kern-Q-1.0.0-Linux-x86_64.zip`.
2. Copy the plug-in for your DAW:

   | File | Destination |
   |---|---|
   | `Kern-Q.vst3` | `~/.vst3/` |
   | `Kern-Q.clap` | `~/.clap/` |

   ```
   mkdir -p ~/.vst3 ~/.clap
   cp -r Kern-Q.vst3 ~/.vst3/
   cp Kern-Q.clap ~/.clap/
   ```
3. Start your DAW (REAPER, Bitwig, Ardour and others) and rescan plug-ins. Kern-Q is listed under **Kernlab**.

The plug-in window needs X11 (it also runs under XWayland) and the usual desktop libraries: freetype, fontconfig, ALSA.

## Uninstalling
Delete `~/.vst3/Kern-Q.vst3` and `~/.clap/Kern-Q.clap`.
