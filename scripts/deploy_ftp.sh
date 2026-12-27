#!/bin/bash
# Deploys pixelgun360.xex AND converted original PG3D-2.7 data packs to an RGH/JTAG Xbox 360 running Aurora FTP.
# Usage: ./scripts/deploy_ftp.sh <xbox_ip> [user] [password] [remote_dir]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
XEX="$ROOT/build/x360/pixelgun360.xex"
DATA_DIR="$ROOT/build/data"
IP="${1:?Usage: $0 <xbox_ip> [user] [password] [remote_dir]}"
USER="${2:-xboxftp}"
PASS="${3:-xboxftp}"
REMOTE="${4:-Hdd1/Games/PixelGun360}"

if [ ! -f "$XEX" ]; then
	echo "ERROR: $XEX not found. Run ./scripts/build_x360.sh first." >&2
	exit 1
fi
if [ ! -f "$DATA_DIR/manifest.bin" ]; then
	echo "ERROR: $DATA_DIR/manifest.bin not found. Run python3 tools/pg3d_convert_v2.py (or tools/packager.py) first." >&2
	exit 1
fi

curl -T "$XEX" --ftp-create-dirs "ftp://$IP/$REMOTE/" --user "$USER:$PASS"
echo "Uploaded pixelgun360.xex -> ftp://$IP/$REMOTE/pixelgun360.xex"

for f in "$DATA_DIR"/*.bin; do
	[ -f "$f" ] || continue
	curl -T "$f" --ftp-create-dirs "ftp://$IP/$REMOTE/data/" --user "$USER:$PASS"
	echo "Uploaded $(basename "$f")"
done

echo "Deploy complete. Launch pixelgun360.xex in Aurora. Logs: game:\\pixelgun360.log"
