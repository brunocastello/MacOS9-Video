# MacOS9-Video

Color depths for the ATI Mobility Radeon 9550 (`ATY,M12` / `ATY,Snowy`) of the 12" iBook G4 mid 2005
(PowerBook6,7) under Mac OS 9.2.2, where only one depth is available. ATI's own drivers freeze this machine.

`VideoProbe` only **reads**: it saves the card's registry properties and display registers to `Video Probe`
on the desktop. Register offsets are those of the Linux `radeon` driver.

`VideoSwitch` shows thousands and 256 colors for a few seconds each and restores the registers.
