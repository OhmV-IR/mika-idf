#!/bin/sh
# Made the sample files in this folder. Needs ffmpeg. Run from this folder: sh make_samples.sh
# library_tests.cpp expects these names, tags and lengths.
set -e
q="-hide_banner -loglevel error -y -fflags +bitexact"
tone() { echo "-f lavfi -i sine=frequency=440:sample_rate=$1:duration=$2"; }
# $1 name, $2 rate, $3 seconds, $4 title, $5 artist, $6 album, $7 track, then the encoder's options
make() {
    name=$1; rate=$2; seconds=$3; title=$4; artist=$5; album=$6; track=$7
    shift 7
    ffmpeg $q $(tone $rate $seconds) -metadata "title=$title" -metadata "artist=$artist" -metadata "album=$album" \
        -metadata "track=$track" -ac 1 -flags:a +bitexact "$@" "$name"
}
make cbr.mp3     22050 3 "Blue Train"   "John Coltrane" "Blue Train"    1/5 -c:a libmp3lame -b:a 24k -id3v2_version 3 -write_id3v1 1
make vbr.mp3     22050 4 "Café Müller"  "Zoë"           "Ünd so"        2   -c:a libmp3lame -q:a 7 -id3v2_version 4
make adts.aac    22050 3 "Night Owl"    "The Owls"      "Nocturne"      3   -c:a aac -b:a 24k -write_id3v2 1 -f adts
make itunes.m4a  22050 2 "Harvest Moon" "Neil"          "Harvest"       4   -c:a aac -b:a 24k
make lossless.flac 8000 2 "Quiet Sea"   "Mara"          "Tides"         5   -c:a flac
make pcm.wav     8000 1 "Beep"          "Lab"           "Signals"       6   -c:a pcm_s16le
make vorbis.ogg  22050 3 "Orchard"      "Fen"           "Seasons"       7   -c:a libvorbis -q:a 0
make voice.opus  48000 2 "Sonnet"       "Reader"        "Poems"         8   -c:a libopus -b:a 16k
make flac-in.oga 8000 2 "Wrapped"       "Mara"          "Tides"         9   -c:a flac -f ogg
ffmpeg $q $(tone 8000 2) -ac 1 -c:a libmp3lame -b:a 8k -map_metadata -1 -id3v2_version 0 -write_xing 0 untagged.mp3
# A cover picture in front of the sound, which the reader has to step over
ffmpeg $q -f lavfi -i testsrc=size=96x96:rate=1:duration=1 -frames:v 1 cover.png
ffmpeg $q $(tone 22050 2) -i cover.png -map 0 -map 1 -c:a libmp3lame -b:a 24k -ac 1 -c:v copy -id3v2_version 3 \
    -metadata title=Cover -metadata:s:v comment="Cover (front)" cover.mp3
rm cover.png
