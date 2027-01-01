#!/bin/sh
# Package the Linux x86_64 engine with the non-system shared libraries and a launcher.
set -eu

tag=${1:?usage: package_linux.sh <tag> [binary] [dist dir]}
binary=${2:-out/build/linux-x64/native/engine/AtomicsEngine}
dist=${3:-dist}
name="engine-${tag}-linux-x64"

rm -rf "$dist/$name"
mkdir -p "$dist/$name/lib"
cp "$binary" "$dist/$name/AtomicsEngine"

for lib in $(ldd "$binary" | awk '{for (i = 1; i <= NF; i++) if ($i ~ /^\//) print $i}' | sort -u); do
  base=$(basename "$lib")
  case "$base" in
    libc.so*|libm.so*|libdl.so*|libpthread.so*|librt.so*|ld-linux*|libgcc_s.so*|libstdc++.so*) continue ;;
  esac
  cp -L "$lib" "$dist/$name/lib/"
done

cat > "$dist/$name/Run.sh" <<'EOF'
#!/bin/sh
DIR="$(cd "$(dirname "$0")" && pwd)"
export LD_LIBRARY_PATH="$DIR/lib:${LD_LIBRARY_PATH:-}"
exec "$DIR/AtomicsEngine" "$@"
EOF
chmod +x "$dist/$name/Run.sh"

cat > "$dist/$name/README-linux.txt" <<'EOF'
Atomics Physics Engine for Linux x86_64

Needs a Vulkan 1.3 graphics driver (NVIDIA, AMD or Intel).
Start the game with ./Run.sh
Saves, docs and shader packs are kept beside the program.
EOF

tar -C "$dist" -czf "$dist/$name.tar.gz" "$name"
ls -l "$dist/$name.tar.gz"
