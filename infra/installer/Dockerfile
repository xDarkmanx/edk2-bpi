# Installer of Debian for the Netrix boards: the own kernel built from the
# sources and the netinst ISO of Debian with that kernel inside.
#
# The cross compiler is the one of the aarch64 packages of Debian; the kernel
# is built out of the source tree (O=), so the tree is mounted read-only.
FROM debian:trixie
LABEL netrix.stage=docker
LABEL org.opencontainers.image.title="netrix installer builder"
LABEL org.opencontainers.image.description="Cross build of the arm64 kernel and of the Debian netinst ISO with it"

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && \
    apt-get -y --no-install-recommends install \
        gcc libc6-dev gcc-aarch64-linux-gnu make bc flex bison libssl-dev libelf-dev dwarves \
        ccache rsync cpio xz-utils xorriso mtools file ca-certificates wget \
        build-essential debhelper kmod libdw-dev python3 rsync && \
    dpkg --add-architecture arm64 && apt-get update && \
    apt-get -y --no-install-recommends install libssl-dev:arm64 && \
    apt-get clean && rm -rf /var/lib/apt/lists/*

# The firmware the kernel configuration builds in (EXTRA_FIRMWARE): newer
# than the packages of Debian, taken from linux-firmware with the checksums
# verified. EXTRA_FIRMWARE_DIR of the kernel configuration points here when
# the source tree does not carry them.
RUN set -e; base=https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/plain; \
    for f in aeonsemi/as21x1x_fw.bin mediatek/mt7988/i2p5ge-phy-pmb.bin; do \
        mkdir -p /lib/firmware/$(dirname $f); wget -q -O /lib/firmware/$f "$base/$f"; \
    done; \
    echo "9016ee573c380bea4b36b352faaac72cb8d38d87c4675be6f2d1066a343ff8ed  /lib/firmware/aeonsemi/as21x1x_fw.bin" > /tmp/fw.sha; \
    echo "643157e984732eccad6aa5e1f80a2be82a6cbf747aac25b54c75eefeccaf8aec  /lib/firmware/mediatek/mt7988/i2p5ge-phy-pmb.bin" >> /tmp/fw.sha; \
    sha256sum -c /tmp/fw.sha

COPY build.sh /usr/local/bin/netrix-installer-build
ENTRYPOINT ["netrix-installer-build"]
