#!/bin/sh
set -e
make
rm -rf iso
mkdir -p iso/PSP_GAME/SYSDIR
cp spark.prx iso/PSP_GAME/SYSDIR/EBOOT.BIN
cp spark.prx iso/PSP_GAME/SYSDIR/BOOT.BIN
mksfoex -s CATEGORY=UG -s DISC_ID=HMBR00001 -s DISC_VERSION=1.00 \
  -s PSP_SYSTEM_VER=6.60 -d BOOTABLE=1 -d REGION=32768 \
  "Spark Runner" iso/PSP_GAME/PARAM.SFO
printf 'HMBR-00001|0000000000000001|0001|G' > iso/UMD_DATA.BIN
# put the songs on the disc as uncompressed audio
command -v ffmpeg >/dev/null || apk add --no-cache ffmpeg
mkdir -p iso/PSP_GAME/USRDIR
for n in 1 2 3; do
  ffmpeg -v error -y -i music$n.mp3 -map_metadata -1 -fflags +bitexact -ar 44100 -ac 2 -c:a pcm_s16le iso/PSP_GAME/USRDIR/SPARK$n.WAV
done
mkisofs -iso-level 4 -xa -A "PSP GAME" -V "SPARK" -sysid "PSP GAME" -o spark.iso iso
echo "Built spark.iso"
