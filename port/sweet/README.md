# Experimental Ubuntu Touch 24.04 port for Redmi Note 10 Pro (`sweet`)

This is a build candidate, **not a tested flashable release**. It uses the Halium 11 kernel configuration, prebuilt DTB, and DTBO from [ubports-sweet/xiaomi-sweet](https://gitlab.com/ubports-sweet/xiaomi-sweet) with the current [UBports generic adaptation tools](https://gitlab.com/ubports/porting/community-ports/halium-generic-adaptation-build-tools) and the 24.04-2.x rootfs. The upstream port targeted Focal (20.04), while the other available flashable ZIP contains Xenial (16.04). No boot on `sweet` has been verified.

The stage keeps the upstream device overlay, including udev, telephony, audio and vendor files, then applies the 24.04-specific overrides from this repository. Those older files still need runtime verification against the new rootfs and Android 11 vendor image. The overlay is installed without `deviceinfo_use_overlaystore`, and the upstream `usr/share/halium-overlay/vendor` overrides are merged into `opt/halium-overlay/vendor`: the 24.04 `mount-halium-overlay` uses only one overlay directory, and without the vendor `init.qcom.usb.rc` override the phone hard-resets about 10 s after the Android container starts.

The boot ramdisk searches for `/data/ubuntu.img` on userdata. Do not add `systempart=/dev/mapper/system` to the kernel command line: the Halium boot script treats the simultaneous image file and system partition settings as a configuration error. The older installer places `ubuntu.img` on userdata and formats that partition, so any installation plan must account for the data loss and backup requirements.

The measured cutout is 74 × 93 pixels at x=503 on the user's 1080 × 2400 panel (MIUI V14.0.8.0.TKFMIXM). Its Android display modes are 60 and 120 Hz. These measurements do not establish HWC2 mode IDs under Ubuntu Touch.

On an Ubuntu 22.04 or newer **x86_64 Linux** build host with at least 15 GB free, run `./prepare.sh` to stage the source, then `./build.sh` to build the device tarball and development rootfs images. The build scripts do not communicate with or flash a phone. Review all outputs and verify checksums before any install plan.

The CI workflow builds the kernel and rootfs in separate jobs. The rootfs job checks the raw ext4 image with `e2fsck` and reads `/etc/os-release` directly from it; a small `sweet-rootfs-verification` artifact records the result. `ubuntu.img.zst` is the compressed raw ext4 image. The generated sparse `system.img` is discarded after verification because it can be recreated from the raw image with `img2simg`. Neither image has been boot-tested.

The candidate still needs boot testing, udev permissions, HWC2, input, power, audio, radio, USB gadget, and video codec work. `tools/flash.sh` remains Pixel-only. Keep a full Android backup and recovery plan before any device test.
