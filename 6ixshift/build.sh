#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

if [ ! -f src/city.bin ]; then
  echo "Error: src/city.bin missing. Run tools/bake_city.py first." >&2
  exit 1
fi

echo "Compressing src/city.bin -> src/city_blob.js ..."
python3 - <<'PY'
import base64, gzip
with open("src/city.bin", "rb") as f:
    raw = f.read()
gz = gzip.compress(raw, compresslevel=9)
b64 = base64.b64encode(gz).decode("ascii")
with open("src/city_blob.js", "w") as out:
    out.write('window.__CITY_BIN_GZ_B64__ = "' + b64 + '";\n')
print(f"city.bin: {len(raw):,} B -> gzip: {len(gz):,} B -> base64 JS: {len(b64)+34:,} B")
PY

HISTOS_BIN="${HISTOS_BIN:-/home/box/.cargo/bin/histos}"
if ! command -v "$HISTOS_BIN" >/dev/null 2>&1; then
  HISTOS_BIN="histos"
fi

echo "Packing 6ixshift.html with $HISTOS_BIN ..."
"$HISTOS_BIN" ./histos.yaml -o ./6ixshift.html
ls -lh ./6ixshift.html
