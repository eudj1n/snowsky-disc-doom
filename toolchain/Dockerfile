# The player's static soft-float toolchain: a copy of snowsky-disc-boot's
# device/Dockerfile.toolchain (MIT, the same owner), itself adapted from diskOS's ui/Dockerfile
# (MIT, toolchain/diskos-tooling.MIT).
# Static musl mipsel soft-float cross GCC 11.2.1, pinned by SHA-256. Programs built with it
# (snowsky-disc-boot's disc-menu, and others) run on the player. Soft float avoids the
# player kernel's FPU delay-slot trap (snowsky-disc-qemu emulator/docs/limits.md#fpu-guard).
FROM --platform=linux/amd64 debian:12-slim@sha256:3783cc01769c7b2b1b83a5c5ad96c815348e28ed7da68e2e3687004faa906251

RUN apt-get update && apt-get install -y --no-install-recommends \
        curl ca-certificates make \
    && rm -rf /var/lib/apt/lists/*

# musl.cc refuses some networks; the Internet Archive's capture of the same file is the
# fallback, checked by the same SHA-256. Nothing of the compiler is redistributed here.
ARG TC_URL=https://musl.cc/mipsel-linux-muslsf-cross.tgz
ARG TC_MIRROR=https://web.archive.org/web/20240316215615id_/https://musl.cc/mipsel-linux-muslsf-cross.tgz
ARG TC_SHA256=a61c3bbf9fbb0be80fe2abdb4ea8b6f5afdf664b5b4104a3784a326270905216
RUN { curl -fsSL --connect-timeout 20 "$TC_URL" -o /tmp/tc.tgz || curl -fsSL --retry 3 "$TC_MIRROR" -o /tmp/tc.tgz; } \
    && echo "$TC_SHA256  /tmp/tc.tgz" | sha256sum -c - \
    && tar -xzf /tmp/tc.tgz -C /opt \
    && rm /tmp/tc.tgz
ENV CROSS=/opt/mipsel-linux-muslsf-cross/bin/mipsel-linux-muslsf-

WORKDIR /src
CMD ["make"]
