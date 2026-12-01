#!/bin/sh
# Compila il VPK (da eseguire dentro l'immagine Docker vitasdk/vitasdk oppure con VitaSDK installato)
set -e
for f in dr_mp3.h dr_flac.h dr_wav.h; do
  [ -f "$f" ] || curl -fsSL -o "$f" "https://raw.githubusercontent.com/mackron/dr_libs/master/$f"
done
[ -f stb_vorbis.c ] || curl -fsSL -o stb_vorbis.c https://raw.githubusercontent.com/nothings/stb/master/stb_vorbis.c
cmake -S . -B build
cmake --build build
echo "Fatto: build/MiaMusica.vpk"
