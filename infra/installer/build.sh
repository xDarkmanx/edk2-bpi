#!/bin/bash
# netrix-installer-build - the Debian installer with the own kernel.
#
# Runs in the container (docker compose run --rm installer). Inputs are
# mounts, outputs go to /out:
#   /src/linux     the kernel sources (read-only, built out of the tree)
#   /src/config    the kernel configuration to start from (olddefconfig
#                  drops what the tree does not have)
#   /src/debian.iso  the Debian netinst ISO of the same release: the
#                  installer of the board is made from it
#   /out           vmlinuz-<ver>, config-<ver>, dtb/, modules-<ver>.tar.xz,
#                  initrd-<ver>.gz (the installer initrd with the modules),
#                  linux-image-<ver>_*.deb and netrix-<ver>-<release>-arm64-netinst.iso
#   /cache         ccache of the compiler (rebuilds)
#   /overlays      device tree overlays (.dts) of the installer, add_overlays()
#
# STAGE=all|kernel|iso  what to build (default all)
# PREBUILT_IMAGE=<path> an existing kernel Image for the iso stage
set -euo pipefail

SRC_LINUX=/src/linux
SRC_CONFIG=/src/config
SRC_ISO=/src/debian.iso
OUT=/out
CACHE=/cache
JOBS=$(nproc)
STAGE=${STAGE:-all}
PREBUILT_IMAGE=${PREBUILT_IMAGE:-}
KVER=""

log() { echo "[installer] $*"; }

# Device tree overlays of the installer into the EFI image of the ISO.
#
# The firmware of the board applies \dtb\overlays\*.dtbo from the file
# system of the image it starts, and the image it starts from the ISO is
# GRUB in the El Torito image (boot/grub/efi.img): the overlays go there
# and reach the installer kernel only. The El Torito image of Debian is
# full, a bigger one is made with the same content.
add_overlays() {
	local img="$1" work=/work/efi new=/work/efi.img dts size

	rm -rf "$work"
	mkdir -p "$work/tree" "$work/dtb/overlays"
	for dts in /overlays/*.dts; do
		[ -f "$dts" ] || continue
		dtc -@ -I dts -O dtb -o "$work/dtb/overlays/$(basename "${dts%.dts}").dtbo" "$dts"
		log "iso: overlay $(basename "$dts") into the EFI image"
	done
	[ -n "$(ls "$work/dtb/overlays")" ] || return 0

	# The content of the original image; its size in KiB plus room for the
	# overlays, a whole number of MiB (El Torito wants multiples of 2048)
	mcopy -i "$img" -s -n ::/efi "$work/tree/"
	size=$(( ($(stat -c%s "$img") / 1024 + 2048 + 1023) / 1024 * 1024 ))
	mkfs.vfat -C -n ESP "$new" "$size"
	mcopy -i "$new" -s "$work/tree/efi" ::/
	mmd -i "$new" ::/dtb ::/dtb/overlays
	mcopy -i "$new" "$work"/dtb/overlays/*.dtbo ::/dtb/overlays/
	install -m 0444 "$new" "$img"
	log "iso: EFI image $(( $(stat -c%s "$img") / 1048576)) MiB with $(ls "$work/dtb/overlays" | wc -l) overlay(s)"
}

# Debian release of the ISO from its .disk/info: "Debian GNU/Linux 13.8.0 ..."
iso_release() {
	sed -n 's/^Debian GNU\/Linux \([0-9]*\.[0-9]*\).*/\1/p' "$1/.disk/info" | head -1
}

build_kernel() {
	local obj=/work/kernel mods=/work/mods
	log "kernel: configuring"
	rm -rf "$obj" "$mods"
	mkdir -p "$obj" "$mods" "$OUT" "$CACHE/ccache"
	cp "$SRC_CONFIG" "$obj/.config"
	export ARCH=arm64
	# The installer runs under UEFI and mounts its own media: the EFI stub
	# with the runtime services (grub-installer needs efivars) and iso9660.
	# The media is read through the card reader: its El Torito image is a
	# SCSI CD, sr_mod is needed for /dev/sr0. The configuration of the
	# board may lack them, they are switched on here for the installer
	# kernel only.
	"$SRC_LINUX/scripts/config" --file "$obj/.config" \
		-e EFI -e EFI_STUB -e EFIVAR_FS -e ISO9660_FS -e UDF_FS -e FAT_FS -e VFAT_FS \
		-e BLK_DEV_SR
	# The firmware built into the kernel lives in utils/firmware/ of the
	# tree of the board; a tree without it takes the copies of the image.
	if [ ! -d "$SRC_LINUX/utils/firmware" ]; then
		"$SRC_LINUX/scripts/config" --file "$obj/.config" --set-str EXTRA_FIRMWARE_DIR /lib/firmware
	fi
	export CROSS_COMPILE="ccache aarch64-linux-gnu-"
	export CCACHE_DIR="$CACHE/ccache"
	export KBUILD_BUILD_USER=netrix
	export KBUILD_BUILD_HOST=installer
	make -C "$SRC_LINUX" O="$obj" olddefconfig
	KVER=$(make -C "$SRC_LINUX" O="$obj" -s kernelrelease)
	echo "$KVER" >"$OUT/version"
	log "kernel: building $KVER with $JOBS jobs"
	make -C "$SRC_LINUX" O="$obj" -j"$JOBS" Image dtbs modules
	log "kernel: modules"
	make -C "$SRC_LINUX" O="$obj" modules_install INSTALL_MOD_PATH="$mods" INSTALL_MOD_STRIP=1
	install -m 0644 "$obj/arch/arm64/boot/Image" "$OUT/vmlinuz-$KVER"
	install -m 0644 "$obj/.config" "$OUT/config-$KVER"
	mkdir -p "$OUT/dtb"
	cp "$obj"/arch/arm64/boot/dts/mediatek/mt7988*.dtb "$OUT/dtb/" 2>/dev/null || true
	tar -C "$mods" -cJf "$OUT/modules-$KVER.tar.xz" lib/modules
	log "kernel: the package (bindeb-pkg)"
	mkdir -p /work/debs
	# The build dependencies are checked for the arm64 host (libssl-dev of
	# another architecture); they are all here for the build, the check is
	# skipped. Only the kernel image package is kept: headers and the rest
	# are of no use for the repository.
	# The packages land in the directory above the object tree.
	if make -C "$SRC_LINUX" O="$obj" -j"$JOBS" bindeb-pkg \
		KDEB_PKGVERSION="$KVER-1" DPKG_FLAGS=--no-check-builddeps \
		>"$OUT/bindeb-pkg.log" 2>&1; then
		mv /work/linux-image-*.deb "$OUT/"
		log "kernel: $(ls "$OUT"/linux-image-*.deb)"
	else
		log "kernel: bindeb-pkg failed, see bindeb-pkg.log (the kernel and the ISO are not affected)"
	fi
	log "kernel: done, $KVER"
}

# The installer initrd with the modules of the own kernel behind it: the
# kernel unpacks the archives of the initrd one after another, one more
# with /lib/modules/<ver> makes modprobe work for everything built as a module.
build_iso() {
	local tree=/work/iso mods=/work/mods-x image release
	log "iso: extracting the Debian ISO"
	rm -rf "$tree" "$mods"
	mkdir -p "$tree" "$mods"
	xorriso -osirrox on -indev "$SRC_ISO" -extract / "$tree" >/dev/null
	chmod -R u+w "$tree"
	release=$(iso_release "$tree")
	if [ -n "$PREBUILT_IMAGE" ]; then
		image="$PREBUILT_IMAGE"
		KVER=${KVER:-unknown}
	else
		[ -f "$OUT/version" ] || { echo "[installer] no kernel built, run the kernel stage first" >&2; exit 1; }
		KVER=$(cat "$OUT/version")
		image="$OUT/vmlinuz-$KVER"
		tar -C "$mods" -xJf "$OUT/modules-$KVER.tar.xz"
		# The initrd of the installer is of the merged-usr layout: lib, bin
		# and sbin are symlinks (lib -> usr/lib) and the files live under
		# usr/. The archive of the modules starts at lib/modules and never
		# carries lib itself: the kernel replaces a symlink with a directory
		# of the same name coming from an archive (clean_path in
		# init/initramfs.c); an empty lib/ instead of the link loses
		# /lib/ld-linux-aarch64.so.1 and /init (a shell script starting the
		# dynamically linked busybox) fails with -2. The links to the build
		# tree of modules_install are of no use in the initrd.
		local list
		list=$(zcat "$tree/install.a64/initrd.gz" | cpio -t 2>/dev/null || true)
		grep -qx usr/lib/modules <<<"$list" \
			|| { echo "[installer] the initrd of Debian has no usr/lib/modules: the layout changed" >&2; exit 1; }
		rm -f "$mods/lib/modules/$KVER/build" "$mods/lib/modules/$KVER/source"
		(cd "$mods" && find lib/modules -print0 | cpio --null -o -H newc --owner=0:0 2>/dev/null | gzip -9) >/work/modules.cpio.gz
		log "iso: the modules go into the installer initrd"
		cat "$tree/install.a64/initrd.gz" /work/modules.cpio.gz >/work/initrd.new
		install -m 0444 /work/initrd.new "$tree/install.a64/initrd.gz"
		cat "$tree/install.a64/gtk/initrd.gz" /work/modules.cpio.gz >/work/initrd.new
		install -m 0444 /work/initrd.new "$tree/install.a64/gtk/initrd.gz"
		cp "$tree/install.a64/initrd.gz" "$OUT/initrd-$KVER.gz"
	fi
	log "iso: kernel $image ($KVER) into install.a64"
	install -m 0444 "$image" "$tree/install.a64/vmlinuz"
	install -m 0444 "$image" "$tree/install.a64/gtk/vmlinuz"
	add_overlays "$tree/boot/grub/efi.img"

	# The board has no monitor: the serial console becomes the first entry.
	local cfg="$tree/boot/grub/grub.cfg"
	if ! grep -q "serial console" "$cfg"; then
		{
			cat <<'G'
set menu_color_normal=cyan/blue
set menu_color_highlight=white/blue

insmod gzio

menuentry 'Install (serial console: ttyS0, 115200)' {
    set background_color=black
    linux    /install.a64/vmlinuz  console=ttyS0,115200n8 earlycon=uart8250,mmio32,0x11000000 keep_bootcon ignore_loglevel
    initrd   /install.a64/initrd.gz
}
G
			tail -n +1 "$cfg" | sed '1,/^insmod gzio/d'
		} >"$cfg.new"
		mv "$cfg.new" "$cfg"
	fi

	sed -i "1s|^Debian GNU/Linux|Debian GNU\/Linux (netrix kernel $KVER)|" "$tree/.disk/info"

	log "iso: packing"
	mkdir -p "$OUT"
	dd if="$SRC_ISO" of=/work/mbr.bin bs=440 count=1 status=none
	rm -f "$tree/boot.catalog"
	local name="netrix-$KVER-${release}-arm64-netinst.iso"
	xorriso -as mkisofs -r -J -joliet-long -cache-inodes \
		-V "NETRIX_${release}_ARM64_N" \
		-partition_sec_hd 32 \
		-append_partition 2 0xef "$tree/boot/grub/efi.img" \
		-G /work/mbr.bin -iso_mbr_part_type 0x83 \
		-c boot.catalog -e boot/grub/efi.img -no-emul-boot \
		-o "$OUT/$name" "$tree" >/dev/null
	log "iso: done, $OUT/$name ($(du -h "$OUT/$name" | cut -f1))"
}

# The container runs as root: the results are handed to the owner of /out.
own() {
	chown -R "$(stat -c %u:%g "$OUT")" "$OUT" 2>/dev/null || true
}

case "$STAGE" in
	kernel) build_kernel; own ;;
	iso) build_iso; own ;;
	all)
		build_kernel
		build_iso
		own
		;;
	*)
		echo "usage: STAGE=all|kernel|iso [PREBUILT_IMAGE=<Image> KVER=<ver>]" >&2
		exit 1
		;;
esac
