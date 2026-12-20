# Everything the build needs besides the sources. The versions here decide what the compiler makes of them, so a change can
# change the image: rebuild and compare. build.sh makes the image from this file when it isn't there yet.
# Ubuntu 22.04
FROM ubuntu@sha256:f8094bc50f643efc04935a4bc01e4050c7e117cfaefc6653c8215aa876f7762f
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      gcc-arm-none-eabi=15:10.3-2021.07-4 \
      binutils-arm-none-eabi=2.38-3ubuntu1+15build1 \
      libnewlib-arm-none-eabi=3.3.0-1.3 \
      make git python3-venv ca-certificates diffutils \
 && rm -rf /var/lib/apt/lists/*
RUN python3 -m venv /v && /v/bin/pip install -q --no-cache-dir --no-deps \
      argcomplete==3.9.3 attrs==26.1.0 colorama==0.4.6 dotty-dict==1.3.1 halo==0.0.31 hid==1.0.9 hjson==3.1.0 \
      jsonschema==4.26.0 jsonschema-specifications==2025.9.1 log-symbols==0.0.14 milc==2.1.0 pillow==12.3.0 \
      platformdirs==4.12.4 Pygments==2.21.0 pyserial==3.5 pyusb==1.3.1 qmk==1.2.0 referencing==0.37.0 rpds-py==0.30.0 \
      six==1.17.0 spinners==0.0.24 termcolor==3.3.0 types-colorama==0.4.15.20261216 typing_extensions==4.16.0
ENV PATH=/v/bin:/usr/bin:/bin
