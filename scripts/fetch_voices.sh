#!/bin/sh
# Downloads OddVoices (Apache-2.0, voices CC0) and compiles its three voices into resources/voices.
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${TMPDIR:-/tmp}/oddvoices-build"
rm -rf "$WORK"
git clone --depth 1 https://gitlab.com/oddvoices/oddvoices.git "$WORK"
(cd "$WORK" && git lfs install --local && git lfs pull)
python3 -m venv "$WORK/.venv"
"$WORK/.venv/bin/pip" install -q "$WORK"
mkdir -p "$ROOT/resources/voices"
for v in air cicada quake; do
  "$WORK/.venv/bin/oddvoices-compile" "$WORK/voices/$v" "$ROOT/resources/voices/$v.voice"
done
