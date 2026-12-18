FROM debian:trixie

LABEL maintainer="Netrix Team"
LABEL description="Builder image for Banana Pi BPI-R4 UEFI firmware (TF-A + EDK2, cross aarch64)"
LABEL org.opencontainers.image.source="https://github.com/xDarkmanx/edk2-bpi"
LABEL version="1.0"

# Отличие от bpi-img: хост теперь x86_64, поэтому нужен кросс-компилятор.
RUN apt-get update && \
    apt-get dist-upgrade -y && \
    apt-get install -y \
        build-essential \
        sudo \
        gcc-aarch64-linux-gnu \
        autoconf \
        automake \
        libtool \
        debhelper-compat \
        libelf-dev \
        autoconf-archive \
        bison \
        flex \
        gawk \
        bc \
        xxd \
        swig \
        cpio \
        fakeroot \
        device-tree-compiler \
        pkg-config \
        stgit \
        python3 \
        python3-dev \
        python3-pyelftools \
        python3-setuptools \
        git \
        wget \
        curl \
        xz-utils \
        bzip2 \
        gzip \
        libssl-dev \
        uuid-dev \
        nasm \
        acpica-tools \
        libmnl-dev \
        libdevmapper-dev \
        grub-efi \
        u-boot-tools \
        kmod \
        parted \
        gdisk \
        dosfstools \
        mtools \
        e2fsprogs \
        locales \
        less \
        mc \
        tree \
        pv \
        rsync \
        nano \
        && \
    apt-get clean && \
    rm -rf /var/lib/apt/lists/*

ENV LANG=en_US.UTF-8
ENV LANGUAGE=en_US:en
ENV LC_ALL=en_US.UTF-8

RUN sed -i -e 's/# en_US.UTF-8 UTF-8/en_US.UTF-8 UTF-8/' /etc/locale.gen && \
    dpkg-reconfigure --frontend=noninteractive locales

RUN useradd -m -d /home/builder -G sudo -s /bin/bash builder && \
    echo "builder ALL=(ALL) NOPASSWD:ALL" >> /etc/sudoers

USER builder
WORKDIR /home/builder

ENV WORKSPACE=/workspace
ENV OUTPUT_DIR=/workspace/output
ENV PATH="/home/builder/.local/bin:${PATH}"

RUN sudo mkdir -p /workspace
VOLUME ["/workspace"]

CMD ["/bin/bash"]
