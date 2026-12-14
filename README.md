# MacOS9-Video

> [!CAUTION]
> ### 🤖 AI-Generated Code Ahead
> **This entire repository was crafted with the help of AI.**
>
> If you are allergic to neural networks, synthesized functions, or autocomplete on steroids, **this repository is not for you**.
> You are kindly invited to close this page and write your code line-by-line in `ed` or `vim`. Everyone else, enjoy!

Video driver (ndrv) for the ATI Mobility Radeon 9550 (`ATY,M12` / `ATY,Snowy`) of the 12" iBook G4 mid 2005
(PowerBook6,7) under Mac OS 9.2.2: 1024x768, 800x600, 640x480 and 512x384, each in 256, thousands and millions
of colors. The external output keeps the ROM's own basic driver.

The build produces `snowy.pef`. It goes into the Mac OS ROM file with
[tbxi](https://github.com/elliotnunn/tbxi), as an entry of `Parcels.src/Parcelfile` placed before the
`a=cofb b=display` one:

    prop flags=0x00009 a=ATY,Snowy_A b=display
    	ndrv flags=0x00006 name=driver,AAPL,MacOS,PowerPC src=snowy.pef.lzss

The ROM file's resource fork must be kept, with the `cfrg` offsets tbxi adjusts.

Register offsets are those of the Linux `radeon` driver; `driver/ndrv.lds` is from Elliot Nunn's classicvirtio
(MIT).
