# Development toolbox: podman build -t vamprland-dev . && toolbox create -i localhost/vamprland-dev vamprland
FROM registry.fedoraproject.org/fedora-toolbox:45
# Xvfb, xdotool, ImageMagick, GTK and Firefox are only for test/nested.sh.
RUN dnf -y install clang lld compiler-rt pkgconf-pkg-config wlroots-devel wayland-devel \
        wayland-protocols-devel libxkbcommon-devel libdrm-devel pixman-devel systemd-devel \
        pango-devel cairo-devel librsvg2-devel gtk-layer-shell wtype swaylock xwayland-satellite \
        foot zsh gdb xorg-x11-server-Xvfb xdotool ImageMagick python3-gobject gtk3 firefox \
        mesa-dri-drivers dejavu-sans-mono-fonts && dnf clean all
RUN set -e; cd /tmp; \
    curl -fsSLo blood.tar.gz https://github.com/anomalyco/blood/releases/download/v0.0.19/blood-0.0.19-linux-x86_64.tar.gz; \
    echo '1ed9c1a22f26a5de04901a0cd2ac4e5dc86fc74dc1151231d30cc01f88a1b9c8  blood.tar.gz' | sha256sum -c; \
    mkdir /opt/blood; tar -xzf blood.tar.gz -C /opt/blood; ln -s /opt/blood/blood /usr/local/bin/; rm blood.tar.gz
