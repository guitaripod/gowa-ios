# Build settings from ascension/.env (local, never committed), for the
# scripts in scripts/apple. Source it; it expects ROOT (ascension/) to be set.
# Sets PS3KIT_DIR and WORK_DIR as absolute paths, plus the settings below.

if [[ -f "$ROOT/.env" ]]; then
    while IFS='=' read -r key value; do
        key="${key//[[:space:]]/}"
        [[ -z "$key" || "$key" == \#* ]] && continue
        value="${value%\"}"; value="${value#\"}"; value="${value%\'}"; value="${value#\'}"
        [[ -z "${!key:-}" ]] && export "$key=$value"
    done < "$ROOT/.env"
fi

abs_path() {
    case "$1" in
        /*) printf '%s' "$1" ;;
        *) printf '%s' "$(cd "$ROOT" && cd "$(dirname "$1")" && pwd)/$(basename "$1")" ;;
    esac
}

PS3KIT_DIR="$(abs_path "${PS3KIT_DIR:-../ps3kit}")"
WORK_DIR="$(abs_path "${WORK_DIR:-../work}")"
BUILD_TYPE="${BUILD_TYPE:-Release}"
SPU_FMA="${SPU_FMA:-1}"
SPU_XFLOAT_APPROX="${SPU_XFLOAT_APPROX:-1}"
SPU_CODEGEN2="${SPU_CODEGEN2:-1}"
export PS3KIT_DIR WORK_DIR BUILD_TYPE SPU_FMA SPU_XFLOAT_APPROX SPU_CODEGEN2

md5sum_of() {
    if command -v md5sum >/dev/null; then md5sum "$1" | cut -d' ' -f1; else md5 -q "$1"; fi
}
sha1sum_of() {
    if command -v sha1sum >/dev/null; then sha1sum "$1" | cut -d' ' -f1 | tr a-f A-F; else shasum -a 1 "$1" | cut -d' ' -f1 | tr a-f A-F; fi
}
cpu_count() {
    getconf _NPROCESSORS_ONLN 2>/dev/null || sysctl -n hw.ncpu
}
