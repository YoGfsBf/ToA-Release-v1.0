#!/usr/bin/env bash
set -euo pipefail

# Extract & transcode Tales of the Abyss (TO7MOV.CVM) .SFD movies to PS Vita SceAvPlayer H.264/AAC .mp4
# Usage:
#   bash scripts/convert_fmvs.sh /path/to/TO7MOV.CVM ./movies           # Convert all 30 FMVs locally
#   bash scripts/convert_fmvs.sh /path/to/TO7MOV.CVM ./movies --test    # Convert AS_001.mp4 (Opening) only
#   VITA_IP=192.168.1.100 bash scripts/convert_fmvs.sh /path/to/TO7MOV.CVM ./movies --upload

CVM="${1:-./TO7MOV.CVM}"
OUT="${2:-./movies}"
TMP="/tmp/toa_sfd_extract"
VITA_IP="${VITA_IP:-}"
VITA_PORT="${VITA_PORT:-1337}"
TEST_ONLY=0
DO_UPLOAD=0

for arg in "${@:3}"; do
    [[ "$arg" == "--test" ]] && TEST_ONLY=1
    [[ "$arg" == "--upload" ]] && DO_UPLOAD=1
done

if [[ ! -f "$CVM" ]]; then
    echo "ERROR: TO7MOV.CVM not found at '$CVM'"
    echo "Usage: bash scripts/convert_fmvs.sh /path/to/TO7MOV.CVM [output_dir] [--test] [--upload]"
    exit 1
fi

if ! command -v ffmpeg >/dev/null 2>&1; then
    echo "ERROR: ffmpeg is required. Install with: sudo apt update && sudo apt install -y ffmpeg"
    exit 1
fi

mkdir -p "$OUT" "$TMP"

python3 - "$CVM" "$OUT" "$TMP" "$TEST_ONLY" << 'PYEOF'
import os, sys, struct, subprocess

cvm_path, out_dir, tmp_dir, test_only = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])

with open(cvm_path, "rb") as f:
    f.seek(0x9800)
    pvd = f.read(2048)
    assert pvd[1:6] == b"CD001", "Invalid CVM ISO9660 PVD"
    root_lba = struct.unpack_from("<I", pvd, 156 + 2)[0]
    root_len = struct.unpack_from("<I", pvd, 156 + 10)[0]
    f.seek(0x1800 + root_lba * 2048)
    d = f.read(root_len)

    entries = []
    off = 0
    while off < root_len:
        rec_len = d[off]
        if rec_len == 0:
            off = ((off // 2048) + 1) * 2048
            continue
        lba = struct.unpack_from("<I", d, off + 2)[0]
        sz  = struct.unpack_from("<I", d, off + 10)[0]
        flags = d[off + 25]
        nlen = d[off + 32]
        name = d[off + 33:off + 33 + nlen].decode("ascii", errors="ignore")
        if nlen > 1 and (flags & 2) == 0 and ".SFD" in name.upper():
            stem = name.split(";")[0].rsplit(".", 1)[0].upper()
            entries.append((stem, 0x1800 + lba * 2048, sz))
        off += rec_len

    if test_only:
        entries = [e for e in entries if e[0] == "AS_001"]

    print(f"[fmv] Processing {len(entries)} movie(s) from {os.path.basename(cvm_path)}...")
    for idx, (stem, file_off, sz) in enumerate(entries, 1):
        mp4 = os.path.join(out_dir, f"{stem}.mp4")
        if os.path.exists(mp4) and os.path.getsize(mp4) > 10000:
            print(f"  [{idx}/{len(entries)}] {stem}.mp4 already exists ({os.path.getsize(mp4)//1024} KB), skipping")
            continue
        sfd = os.path.join(tmp_dir, f"{stem}.sfd")
        print(f"  [{idx}/{len(entries)}] Extracting {stem}.SFD ({sz/1048576:.1f} MB)...")
        f.seek(file_off)
        rem = sz
        with open(sfd, "wb") as sf:
            while rem > 0:
                chunk = f.read(min(rem, 4 * 1024 * 1024))
                if not chunk:
                    break
                sf.write(chunk)
                rem -= len(chunk)

        print(f"  [{idx}/{len(entries)}] Transcoding {stem}.mp4 (Vita H.264 Main@L3.1 + AAC 48kHz)...")
        cmd = [
            "ffmpeg", "-y", "-v", "warning",
            "-i", sfd,
            "-map", "0:v:0", "-map", "0:a:0?",
            "-c:v", "libx264", "-profile:v", "main", "-level:v", "3.1",
            "-pix_fmt", "yuv420p",
            "-vf", "scale=trunc(iw/16)*16:trunc(ih/16)*16",
            "-crf", "20", "-maxrate", "3500k", "-bufsize", "7000k",
            "-c:a", "aac", "-ar", "48000", "-ac", "2", "-b:a", "128k",
            "-movflags", "+faststart",
            mp4
        ]
        subprocess.run(cmd, check=True)
        os.remove(sfd)
        print(f"    -> Done: {stem}.mp4 ({os.path.getsize(mp4)/1048576:.1f} MB)")
PYEOF

if [[ "$DO_UPLOAD" -eq 1 ]]; then
    if [[ -z "$VITA_IP" ]]; then
        echo "ERROR: Set VITA_IP=<your-vita-ip> when using --upload."
        exit 1
    fi
    echo "[fmv] Uploading MP4(s) to Vita ($VITA_IP:$VITA_PORT -> ux0:/data/toa/movies/)..."
    if [[ "$TEST_ONLY" -eq 1 ]]; then
        curl --ftp-create-dirs -T "$OUT/AS_001.mp4" "ftp://$VITA_IP:$VITA_PORT/ux0:/data/toa/movies/AS_001.mp4"
    else
        for mp4 in "$OUT"/*.mp4; do
            [[ -f "$mp4" ]] || continue
            base="$(basename "$mp4")"
            echo "  Uploading $base..."
            curl -s --ftp-create-dirs -T "$mp4" "ftp://$VITA_IP:$VITA_PORT/ux0:/data/toa/movies/$base"
        done
    fi
else
    echo "[fmv] Done! Copy the .mp4 files from '$OUT' to ux0:data/toa/movies/ on your PS Vita."
fi
