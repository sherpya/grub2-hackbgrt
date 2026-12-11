# HackBGRT for Ventoy

<img src="logo.png" width="480" alt="Ventoy Live Rescue">

Display a custom boot logo when starting a Windows or Linux ISO from Ventoy.
This setup was tested with Ventoy 1.1.19 on x86_64 UEFI, using the GRUB 2.04
module from this branch. The logo lasts for one boot. The Ventoy menu theme
and the firmware logo are independent of it.

## Build the module

From the root of the `2.04` branch, build the module with `make`. The
following commands select GNU C11 for the older GRUB sources on recent GCC.

```sh
export CFLAGS='-O2 -std=gnu11 -fcommon'
export HOST_CFLAGS="$CFLAGS" TARGET_CFLAGS="$CFLAGS"
make prepare
make -j8
```

The output is `grub-2.04/buildx86_64/hackbgrt.mod`. Use this module for
Ventoy. Skip `make install`, which would change the host GRUB installation.

## Convert the logo

From the repository root, use ImageMagick to convert [logo.png](logo.png)
to the uncompressed 24-bit BMP that HackBGRT reads at boot.

```sh
magick ventoy/logo.png -resize 480x240 -background black -alpha remove -alpha off \
  -type TrueColor -depth 8 -compress none BMP3:ventoy/logo.bmp
```

The [source PNG](logo.png) was generated with [this prompt](prompt.txt) and
optimized with `pngout -y logo.png`. The conversion produces a 480×240 logo.

| Property | Expected by this module |
| --- | --- |
| Size | No fixed resolution. The module positions the image without resizing it. We tested 480×240 and 408×240. |
| Colors | 24-bit RGB (8 bits per channel), one plane, no palette or alpha channel. Use a black background for a black boot screen. |
| Format | Uncompressed Windows BMP3, 40-byte DIB header, pixel data at byte 54. Both color count fields must be zero. |
| Pixel data | Use a positive height and set `biSizeImage` to the pixel data size including 4-byte row padding. The loader reads that many bytes. |

## Enable automatic loading

1. On the **first Ventoy partition**, the one containing the ISOs, create
   `/ventoy/` if needed. Copy `hackbgrt.mod`, [hackbgrt.vcfg](hackbgrt.vcfg)
   and the generated `logo.bmp` there.
2. Use [ventoy.json](ventoy.json) as a starting point. If you already have
   `/ventoy/ventoy.json`, merge the two entries into its
   `custom_boot_uefi` array. Keep your other plugins and theme settings.
   The example sets `theme.gfxmode` to the tested resolution of 1920×1080.
3. Set each `file` to the exact ISO path from the root of that partition,
   including case and extension. Update it when replacing or renaming an ISO.
   Keep `vcfg` set to `/ventoy/hackbgrt.vcfg`.
4. Boot Ventoy in UEFI mode, select the ISO and choose **Boot in normal mode**.
   No F6 keypress is needed.

The example selects Ubuntu Desktop 26.10 and Windows 11. To disable automatic
loading for one ISO, remove its entry from `custom_boot_uefi`.

A `.vcfg` replaces Ventoy's default handler for the selected ISO. The script
uses Ventoy's OS detection, shows the secondary menu when enabled, loads
HackBGRT for Linux or Windows and calls Ventoy's UEFI loader. It relies on
internal GRUB functions that may change between Ventoy releases.

## Optional F6 shortcut

For manual loading, copy [ventoy_grub.cfg](ventoy_grub.cfg) to `/ventoy/`
alongside the module and bitmap. If you already use an F6 menu, merge the
commands into it. Press **F6** once at the main Ventoy menu, wait for the
confirmation and select an ISO. This also works without the JSON rules.

If the module fails to load, check the architecture and the GRUB version.
Ventoy's Secure Boot policy can also restrict external modules. The tests
used QEMU and OVMF with Secure Boot off.
