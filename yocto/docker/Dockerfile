# Environnement de build Yocto Scarthgap (5.0)
# Ubuntu 24.04 fait partie des distributions supportees par Scarthgap,
# ce qui n'est pas forcement le cas de la machine hote.
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

# Paquets demandes par la doc Yocto pour Ubuntu, + quelques outils pratiques
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential chrpath cpio debianutils diffstat file gawk gcc git \
        iputils-ping libacl1 lz4 locales python3 python3-git python3-jinja2 \
        python3-pexpect python3-pip python3-subunit socat texinfo unzip wget \
        xz-utils zstd bzip2 patch ca-certificates nano tmux \
    && rm -rf /var/lib/apt/lists/* \
    && locale-gen en_US.UTF-8

# BitBake veut une locale UTF-8
ENV LANG=en_US.UTF-8
ENV LC_ALL=en_US.UTF-8

# BitBake refuse de tourner en root. On cree un utilisateur avec le meme
# UID/GID que sur l'hote, sinon les fichiers crees dans les volumes
# appartiennent a un autre utilisateur.
# (l'image ubuntu:24.04 a deja un utilisateur "ubuntu" en 1000, on l'enleve)
ARG UID=1000
ARG GID=1000
RUN userdel -r ubuntu 2>/dev/null || true \
    && (groupadd -g ${GID} builder || true) \
    && useradd -m -u ${UID} -g ${GID} -s /bin/bash builder

USER builder
WORKDIR /work/yocto
