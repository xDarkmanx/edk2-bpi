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
        gcc-aarch64-linux-gnu make bc flex bison libssl-dev libelf-dev dwarves \
        ccache rsync cpio xz-utils xorriso mtools file ca-certificates \
        dpkg-dev && \
    apt-get clean && rm -rf /var/lib/apt/lists/*

COPY build.sh /usr/local/bin/netrix-installer-build
ENTRYPOINT ["netrix-installer-build"]
