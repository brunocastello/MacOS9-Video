# MacOS9-Video

> [!CAUTION]
> ### 🤖 AI-Generated Code Ahead
> **This entire repository was crafted with the help of AI.**
>
> If you are allergic to neural networks, synthesized functions, or autocomplete on steroids, **this repository is not for you**.
> You are kindly invited to close this page and write your code line-by-line in `ed` or `vim`. Everyone else, enjoy!

**Monitor Support** is an extension that gives the 12" iBook G4 mid 2005 (PowerBook6,7, `ATY,Snowy`) a real screen driver under
Mac OS 9.2.2. The Mac OS ROM file stays as installed.

- Built-in screen: 1024x768, 800x600, 640x480 and 512x384 in 256, thousands and millions of colors, and the brightness keys
- External monitor: 256, thousands and millions of colors, resolutions read from the monitor (EDID), up to 2560x1600 in millions; a
  common list up to 1920x1200 if the monitor does not say
- No phantom second screen when no monitor is connected
- Needed by [Sleep Support](https://github.com/brunocastello/MacOS9-Sleep), which must load after it: keep the file names

On any other Mac it does nothing.

## Install

Decode `MonitorSupport.bin` with StuffIt Expander, drag **Monitor Support** onto the System Folder's **Extensions** folder, restart.
Connect an external monitor before switching the Mac on. If the screen fails at startup, hold **Shift**: the ROM's own basic driver
goes on, and the extension can be removed.

**MonitorCheck** is optional: it writes "Monitor Log" to the desktop, for bug reports. The log holds the Mac's display properties.

## Source

`driver/` is the driver, built once for each output; `extension/` puts it in the place of the ROM's; `check/` is MonitorCheck.
Register offsets are those of the Linux `radeon` driver; `driver/ndrv.lds` is from Elliot Nunn's classicvirtio (MIT).
