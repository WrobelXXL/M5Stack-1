# Baut dasselbe Programm wie für den M5Stack als Linux-Programm (eine Datei ohne Abhängigkeiten).
# docker build -f web/Dockerfile --output ziel .
FROM alpine:3.22 AS bau
RUN apk add --no-cache build-base linux-headers openssl-dev openssl-libs-static zlib-dev zlib-static curl
WORKDIR /bau
# Dieselben Versionen wie in platformio.ini
RUN curl -fsSL https://github.com/m5stack/M5GFX/archive/refs/tags/0.3.1.tar.gz | tar xz \
 && mkdir json && curl -fsSL -o json/ArduinoJson.h https://github.com/bblanchon/ArduinoJson/releases/download/v7.4.3/ArduinoJson-v7.4.3.h
# Der JPEG-Dekoder kopiert Bildzeilen überlappend. Dafür ist nur memmove erlaubt, memcpy bricht hier ab
RUN sed -i 's/memcpy(d += rx \* 3, s_ += mx \* 3/memmove(d += rx * 3, s_ += mx * 3/' M5GFX-0.3.1/src/lgfx/utility/lgfx_tjpgd.c \
 && grep -q 'memmove(d += rx' M5GFX-0.3.1/src/lgfx/utility/lgfx_tjpgd.c

ENV GFX=/bau/M5GFX-0.3.1/src SCHALTER="-O2 -w -ffunction-sections -fdata-sections -DLGFX_LINUX_FB -DHELIX_OHNE_SBR"
# Dreimal so fein zeichnen wie das Gerät, mit den passenden Symbolen und Schriften aus web/grafik.cpp
ENV FEIN=3
RUN mkdir gfx && cd gfx \
 && ls $GFX/lgfx/utility/*.c | xargs -P"$(nproc)" -I{} sh -c 'gcc $SCHALTER -I$GFX -c "$1" -o "u_$(basename "$1" .c).o"' _ {} \
 && ls $GFX/lgfx/v1/*.cpp | xargs -P"$(nproc)" -I{} sh -c 'g++ -std=gnu++20 $SCHALTER -I$GFX -c "$1" -o "$(basename "$1" .cpp).o"' _ {}

COPY lib/helix-aac/src helix
RUN mkdir aac && cd aac \
 && ls ../helix/libhelix-aac/*.c | xargs -P"$(nproc)" -I{} sh -c 'gcc $SCHALTER -DUSE_DEFAULT_STDLIB -I../helix -c "$1" -o "$(basename "$1" .c).o"' _ {} \
 && g++ -std=gnu++20 $SCHALTER -I../helix -c ../helix/utils/helix_memory.cpp -o helix_memory.o

COPY include include
COPY src src
COPY web web
ARG VERSION=lokal ZUSATZ=
RUN rm src/fernupdate.cpp src/grafik.cpp && mkdir prg && ls src/*.cpp web/*.cpp | VERSION="$VERSION" ZUSATZ="$ZUSATZ" xargs -P"$(nproc)" -I{} sh -c \
   'g++ -std=gnu++20 $SCHALTER $ZUSATZ -DFEIN=$FEIN -DFIRMWARE_VERSION="\"$VERSION\"" -DARDUINOJSON_ENABLE_ARDUINO_STRING=1 -DARDUINOJSON_ENABLE_ARDUINO_STREAM=1 \
      -Iinclude -Iweb/ersatz -Ijson -Ihelix -I$GFX -c "$1" -o "prg/$(basename "$1" .cpp).o"' _ {} \
 && g++ -static -s -Wl,--gc-sections -o m5stack-web prg/*.o gfx/*.o aac/*.o -lssl -lcrypto -lz

FROM scratch
COPY --from=bau /bau/m5stack-web /
