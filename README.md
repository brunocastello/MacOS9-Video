# MacOS9-Video

256, thousands and millions of colors, at 1024x768, 800x600, 640x480 and 512x384, for the ATI Mobility Radeon
9550 (`ATY,M12` / `ATY,Snowy`) of the 12" iBook G4 mid 2005 (PowerBook6,7) under Mac OS 9.2.2. ATI's own
drivers freeze this machine.

`driver/` is the video driver (ndrv); `drvtest/` runs its code in an application first; `check/` holds the
diagnostics. Register offsets are those of the Linux `radeon` driver; `driver/ndrv.lds` is from Elliot Nunn's
classicvirtio (MIT).
