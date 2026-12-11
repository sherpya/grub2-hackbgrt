HackBGRT for GRUB 2
===================

`hackbgrt` publishes a boot logo in the ACPI Boot Graphics Resource Table
(BGRT) for the current boot. It runs under x86 UEFI GRUB and can create a
BGRT when the firmware supplies an ACPI 2.0 XSDT without one. A boot splash
that reads the BGRT can then use the image. The firmware controls the logo
visible before GRUB starts.

Inspired by the [HackBGRT EFI application](https://github.com/Metabolix/HackBGRT).

Build and installation
----------------------

Build against the same GRUB sources and EFI target as the bootloader that will
load the module. The `grub/` submodule pins the default build to the upstream
`grub-2.14` tag. From `grub2-hackbgrt/`, run

```sh
git submodule update --init grub
make -j"$(nproc)"
```

The result is `build/x86_64-efi/grub-core/hackbgrt.mod`. Use
`make -j"$(nproc)" platform=i386` for 32-bit EFI. To choose another source
tree, pass `grub_src=/path/to/grub`. Use `make clean` before switching source
trees for the same target.

The build prepares the GRUB source tree with `GRUB_CONTRIB` pointing to this
project's `src/` directory. A Git checkout needs GRUB's bootstrap prerequisites
(including `autoconf-archive` for 2.14)
and access to its pinned gnulib revision on the first build. Use a dedicated
GRUB checkout if you already use `GRUB_CONTRIB` for other modules. You can also
include `src/hackbgrt/` alongside your other modules in a shared contrib tree.

After building, `sudo make install` installs the module and list entries in
`/usr/lib/grub/<platform>-efi/`, plus `/etc/grub.d/01_hackbgrt`. Pass the same
`platform` used to build it. To stage the installation in a directory, run
`make install DESTDIR=/path/to/staging`. The local Arch package recipe builds
from this checkout with `makepkg` in `archlinux/`.

For an existing GRUB installation, deploy the module and its dependencies to
the module directory actually used by that EFI image (`$prefix/$grub_cpu-efi`
inside GRUB), or include `hackbgrt` when building a standalone image. Generating
`grub.cfg` alone only updates the configuration. Like GRUB's `acpi` command,
`hackbgrt` is restricted when GRUB lockdown is active.

Windows entries on Debian
-------------------------

The optional `29_windows_hackbgrt` script invokes `os-prober` itself and
generates one Windows Boot Manager entry per detected EFI System Partition.
With the module installed, set these values in a file under
`/etc/default/grub.d/` such as `sherpya.cfg`.

```sh
GRUB_DISABLE_OS_PROBER=true
export GRUB_HACKBGRT_LOGO="/EFI/grub/lenovo.bmp"
```

The first setting disables the stock `30_os-prober` entries. Export the
logo path so the new script receives it from `grub-mkconfig`. The path
starts at the root of the Windows EFI partition and defaults to the value
above. Windows can still start if the BMP or module is missing.

Disable any previous custom Windows entry, then run

```sh
sudo install -m755 29_windows_hackbgrt /etc/grub.d/
sudo update-grub
```

Use in grub.cfg
---------------

Put an uncompressed 24-bit BMP with a 40-byte DIB header on a filesystem
that GRUB can read. For example, with the BMP at `EFI/logos/logo.bmp` on the
EFI System Partition, use these commands before loading the OS. To test them
for one boot, press `c` at the GRUB menu, enter the commands, then press
`Esc` and start the usual entry.

```grub
insmod hackbgrt
search --file --set=logodev /EFI/logos/logo.bmp
hackbgrt ($logodev) image=/EFI/logos/logo.bmp,x=center,y=center
```

* `image=/path.bmp` loads the file from the specified partition. `image=keep`
  keeps the existing image, and `image=remove` removes the BGRT from the XSDT.
  The installed `01_hackbgrt` uses `image=keep` by default.
* `x` and `y` accept a nonnegative pixel offset, `keep`, or `center`. The
  default for a replacement is `center`. HackBGRT centers the logo horizontally
  and places its midpoint one third of the way down the screen. It uses
  GRUB's active graphics mode, falling back to the UEFI graphics output
  protocol (GOP) when GRUB is in text mode. Run `hackbgrt` after switching
  to the desired graphics mode. `keep` uses the previous offset, or zero
  when there is no previous image.
* To choose among several images, pass one argument per candidate, for example
  `image=/a.bmp,weight=3 image=/b.bmp,weight=1`. The default weight is 1.
  A zero weight skips that candidate.

The command publishes the BMP in memory. A replacement has its BGRT `Displayed`
bit clear because GRUB has not drawn it. `image=keep` preserves firmware status
when the coordinates stay the same. On Linux, compare the image and read the
offsets after boot (adjust the ESP mount point as needed).

```sh
cmp /boot/efi/EFI/logos/logo.bmp /sys/firmware/acpi/bgrt/image
cat /sys/firmware/acpi/bgrt/{xoffset,yoffset,status}
```

If Windows shows its blue logo even though `lsacpi -2` lists the HackBGRT
table, check the image position. In Windows PE 11, a valid BGRT with the
bitmap outside the boot screen produces the blue Windows logo. To test for
one boot, press `e` on the Windows entry and set `,x=32,y=32` on the
`image=` argument before starting the entry with `Ctrl+X`. If the image
appears near the upper left, use the Windows boot resolution to center it.
