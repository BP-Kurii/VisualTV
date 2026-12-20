#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Patrick Baumgartner
# Demo-Video aller Musik-Visualisierungen: jeder Effekt läuft N Sekunden zu einem anderen Lied aus
# ./assets-test (mit Unterordnern), Name und Beschreibung werden eingeblendet, sanfte Übergänge.
#
#   ./demo-video.sh [-f mp4|mkv|avi|mpeg] [-s SEK] [-r 720|1080|1440|2160] [--fps N] [--3d]
#                   [-e tunnel,disco,…] [-a ORDNER] [--seed N] [-o DATEI]
set -euo pipefail

HERE="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
FORMAT=mp4 SECS=20 RES=1080 FPS=30 STEREO=0 EFFECTS="" AUDIO_DIR="$HERE/assets-test" SEED=$RANDOM OUT=""

usage() {
    cat <<EOF
Demo-Video aller Visualisierungen erstellen

  -f, --format FORMAT   mp4 (Standard), mkv, avi oder mpeg
  -s, --seconds SEK     Sekunden pro Effekt (Standard: $SECS)
  -r, --resolution H    Bildhöhe: 720, 1080 (Standard), 1440 oder 2160
      --fps N           Bilder pro Sekunde (Standard: $FPS)
      --3d              3D (Oben/Unten), für 3D-Fernseher
  -e, --effects LISTE   nur diese Effekte, z. B. disco,orbs,ocean (Liste: visualtv-viz --list)
  -a, --audio ORDNER    Musikordner (Standard: ./assets-test mit Unterordnern)
      --seed N          gleiche Zahl = gleiche Liedauswahl
  -o, --output DATEI    Zieldatei (Standard: dist/VisualTV-Demo-<auflösung>.<format>)
EOF
}

while (($#)); do
    case "$1" in
        -f|--format) FORMAT="$2"; shift ;;
        -s|--seconds) SECS="$2"; shift ;;
        -r|--resolution) RES="$2"; shift ;;
        --fps) FPS="$2"; shift ;;
        --3d) STEREO=1 ;;
        -e|--effects) EFFECTS="$2"; shift ;;
        -a|--audio) AUDIO_DIR="$2"; shift ;;
        --seed) SEED="$2"; shift ;;
        -o|--output) OUT="$2"; shift ;;
        -h|--help) usage; exit 0 ;;
        *) echo "Unbekannte Option: $1" >&2; usage >&2; exit 2 ;;
    esac
    shift
done

case "$FORMAT" in mp4|mkv|avi|mpeg|mpg) ;; *) echo "Format muss mp4, mkv, avi oder mpeg sein." >&2; exit 2 ;; esac
[[ "$FORMAT" == mpg ]] && FORMAT=mpeg
case "$RES" in 720) W=1280 ;; 1080) W=1920 ;; 1440) W=2560 ;; 2160) W=3840 ;; *) echo "Auflösung: 720, 1080, 1440 oder 2160" >&2; exit 2 ;; esac
H=$RES
[[ "$SECS" =~ ^[0-9]+$ ]] && ((SECS >= 5)) || { echo "Mindestens 5 Sekunden pro Effekt." >&2; exit 2; }
[[ "$FORMAT" == mpeg && "$FPS" != 25 && "$FPS" != 30 && "$FPS" != 50 && "$FPS" != 60 ]] && { echo "MPEG-2 kann nur 25, 30, 50 oder 60 fps." >&2; exit 2; }

for c in ffmpeg ffprobe fc-match; do command -v "$c" >/dev/null || { echo "Fehlt: $c" >&2; exit 1; }; done
VIZ="$HERE/build/visualtv-viz"
[[ -x "$VIZ" ]] || VIZ="$(command -v visualtv-viz || true)"
[[ -x "$VIZ" ]] || { echo "visualtv-viz nicht gefunden – erst bauen: cmake -S . -B build && cmake --build build -j" >&2; exit 1; }
FONT="$(fc-match -f '%{file}' 'DejaVu Sans:bold')"
EXT=$FORMAT; [[ "$FORMAT" == mpeg ]] && EXT=mpg
TAG=$([[ $STEREO == 1 ]] && echo "${RES}p-3D" || echo "${RES}p")
[[ -n "$OUT" ]] || { mkdir -p "$HERE/dist"; OUT="$HERE/dist/VisualTV-Demo-$TAG.$EXT"; }

# --- effects ------------------------------------------------------------------
declare -a IDS NAMES DESCS
while IFS=$'\t' read -r id name desc; do
    [[ -z "$EFFECTS" || ",$EFFECTS," == *",$id,"* ]] || continue
    IDS+=("$id"); NAMES+=("$name"); DESCS+=("$desc")
done < <("$VIZ" --list)
((${#IDS[@]})) || { echo "Keine passenden Effekte (siehe visualtv-viz --list)." >&2; exit 1; }

# --- music: shuffled (reproducible with --seed), one song per effect ------------
declare -a SONGS
while IFS= read -r -d '' f; do SONGS+=("$f"); done < <(
    find "$AUDIO_DIR" -type f \( -iname '*.mp3' -o -iname '*.flac' -o -iname '*.ogg' -o -iname '*.opus' \
        -o -iname '*.m4a' -o -iname '*.aac' -o -iname '*.wav' -o -iname '*.wma' \) -print0 |
    while IFS= read -r -d '' f; do   # order by hash(seed + path): shuffled, but the same for the same seed
        printf '%s\t%s\0' "$(printf '%s:%s' "$SEED" "$f" | md5sum | cut -c1-16)" "$f"
    done | sort -z | cut -z -f2-)
((${#SONGS[@]})) || { echo "Keine Musik in $AUDIO_DIR gefunden." >&2; exit 1; }

# --- codecs per format (segments use the final codecs, joined without re-encoding) --------
case "$FORMAT" in
    mp4|mkv) VC=(-c:v libx264 -preset medium -crf 18 -pix_fmt yuv420p -profile:v high)
             [[ $STEREO == 1 ]] && VC+=(-x264-params frame-packing=4)   # TV switches to 3D by itself
             AC=(-c:a aac -b:a 192k) ;;
    avi)     VC=(-c:v mpeg4 -vtag xvid -q:v 3 -pix_fmt yuv420p); AC=(-c:a libmp3lame -b:a 192k) ;;
    mpeg)    VC=(-c:v mpeg2video -b:v $((H * 14))k -maxrate $((H * 20))k -bufsize $((H * 20))k -g 15 -bf 2 -pix_fmt yuv420p)
             AC=(-c:a mp2 -b:a 256k) ;;
esac

TMP="$(mktemp -d "${TMPDIR:-/tmp}/visualtv-demo.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
fsz() { awk -v h="$1" -v k="$2" 'BEGIN{printf "%d", h*k}'; }

N=${#IDS[@]}
echo "Demo: $N Effekte × ${SECS} s, ${W}×${H} @ ${FPS} fps$([[ $STEREO == 1 ]] && echo ', 3D Oben/Unten') → $OUT"
: > "$TMP/list.txt"
for i in "${!IDS[@]}"; do
    id=${IDS[$i]} song=${SONGS[$((i % ${#SONGS[@]}))]}
    dur=$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$song" 2>/dev/null || echo 0)
    # start a third into the song (past the intro), but leave room for the segment
    ss=$(awk -v d="${dur:-0}" -v s="$SECS" 'BEGIN{x=d*0.33; if (x>d-s-2) x=d-s-2; if (x<0) x=0; printf "%.1f", x}')
    printf '[%2d/%d] %-18s %s (ab %s s)\n' $((i + 1)) "$N" "${NAMES[$i]}" "$(basename "$song")" "$ss"

    # overlay text: effect name + description + counter, fading in and out (text files: no escaping trouble)
    printf '%s' "${NAMES[$i]}" > "$TMP/name.txt"
    # long descriptions: two balanced lines (break at a space), otherwise they run off the right edge
    d="${DESCS[$i]}"
    if ((${#d} > 90)); then printf '%s' "$d" | fold -s -w $(( (${#d} + 1) / 2 + 10 )) | sed 's/ *$//' > "$TMP/desc.txt"
    else printf '%s' "$d" > "$TMP/desc.txt"; fi
    printf '%d / %d' $((i + 1)) "$N" > "$TMP/count.txt"
    th=$H   # (in 3D the text is drawn on a full-height copy of each eye)
    a="alpha='if(lt(t,0.4),0,if(lt(t,1.1),(t-0.4)/0.7,if(lt(t,$SECS-1.6),1,max(0,($SECS-0.9-t)/0.7))))'"
    dt="drawtext=fontfile=$FONT:textfile=$TMP/name.txt:fontsize=$(fsz $th 0.058):fontcolor=white:borderw=$(fsz $th 0.003):bordercolor=black@0.6:shadowx=2:shadowy=2:x=w*0.04:y=h*0.855:$a"
    dt+=",drawtext=fontfile=$FONT:textfile=$TMP/desc.txt:fontsize=$(fsz $th 0.024):fontcolor=white@0.85:borderw=2:bordercolor=black@0.6:x=w*0.04:y=h*0.855+$(fsz $th 0.068):$a"
    dt+=",drawtext=fontfile=$FONT:textfile=$TMP/count.txt:fontsize=$(fsz $th 0.026):fontcolor=white@0.7:borderw=2:bordercolor=black@0.6:x=w*0.96-tw:y=h*0.05:$a"
    fade="fade=t=in:st=0:d=0.5,fade=t=out:st=$((SECS - 1)):d=1"
    if [[ $STEREO == 1 ]]; then
        # top-and-bottom: draw the text on each eye at full height (otherwise it would look stretched), stack again
        vf="[0:v]split[l][r];[l]crop=iw:ih/2:0:0,scale=iw:ih*2,$dt,scale=iw:ih/2[lt];[r]crop=iw:ih/2:0:ih/2,scale=iw:ih*2,$dt,scale=iw:ih/2[rt];[lt][rt]vstack,$fade[v]"
    else
        vf="[0:v]$dt,$fade[v]"
    fi
    viz=("$VIZ" --input "$song" --ss "$ss" --duration "$SECS" --preset "$id" --mode fixed
         --width "$W" --height "$H" --fps "$FPS" --title --drops darkflash,shockwave,palette,desaturate --raw)
    [[ $STEREO == 1 ]] && viz+=(--stereo tab --depth 0.7)
    "${viz[@]}" 2>>"$TMP/viz.log" |
        ffmpeg -hide_banner -loglevel error -y \
            -f rawvideo -pix_fmt bgr0 -video_size "${W}x${H}" -framerate "$FPS" -i pipe:0 \
            -ss "$ss" -t "$SECS" -i "$song" \
            -filter_complex "$vf;[1:a:0]aformat=sample_rates=48000:channel_layouts=stereo,afade=t=in:d=0.5,afade=t=out:st=$((SECS - 1)):d=1[a]" \
            -map '[v]' -map '[a]' -t "$SECS" "${VC[@]}" "${AC[@]}" "$TMP/seg$i.mkv" ||
        { echo "Fehler bei ${NAMES[$i]} – Log: $TMP/viz.log" >&2; trap - EXIT; exit 1; }
    echo "file '$TMP/seg$i.mkv'" >> "$TMP/list.txt"
done

echo "Füge zusammen …"
mux=()
case "$FORMAT" in
    mp4)  mux=(-movflags +faststart) ;;
    mkv)  [[ $STEREO == 1 ]] && mux=(-metadata:s:v:0 stereo_mode=top_bottom) ;;
    mpeg) mux=(-f vob) ;;   # MPEG-2 program stream
esac
ffmpeg -hide_banner -loglevel error -y -f concat -safe 0 -i "$TMP/list.txt" -c copy "${mux[@]}" "$OUT"
echo "Fertig: $OUT ($(du -h "$OUT" | cut -f1), $(ffprobe -v error -show_entries format=duration -of csv=p=0 "$OUT" | cut -d. -f1) s)"
