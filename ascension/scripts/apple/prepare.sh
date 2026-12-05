#!/usr/bin/env bash
# Make the game-specific sources from YOUR OWN decrypted EBOOT.ELF on macOS or
# Linux: the same steps as scripts/windows/prepare.ps1. Nothing made here may
# be shared (it is translated game code; .gitignore keeps it out of git).
#
#   scripts/apple/prepare.sh            # everything
#   scripts/apple/prepare.sh --force    # redo the steps that are already done
#
# Input: $WORK_DIR/pristine/EBOOT.ELF, the decrypted disc EBOOT of BCES01741
# 1.00 (convert a US BCUS98232 1.00 one first with us_eboot.to_eu: README.md).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=env.sh
. "$ROOT/scripts/apple/env.sh"

FORCE=0
[[ "${1:-}" == "--force" ]] && FORCE=1

KIT="$PS3KIT_DIR/tools"
TOOLS="$ROOT/tools"
META="$ROOT/meta"
RECOMP="$ROOT/src/recomp"
SPU="$ROOT/src/spu"
LOGS="$ROOT/build/logs"
PRISTINE="$WORK_DIR/pristine/EBOOT.ELF"
PATCHDIR="$WORK_DIR/patches"
ALLON="$PATCHDIR/all-on.ELF"
SITES="$META/patch_sites.json"
TABLE="$ROOT/host/ascension_patch_table.inc"
PY="${PYTHON:-python3}"
mkdir -p "$LOGS" "$PATCHDIR" "$META/spu"

step() {
    local name="$1" log="$2"; shift 2
    echo "== $name (log: $log)"
    local t0=$SECONDS
    if ! "$@" >"$log" 2>&1; then
        echo "FAILED: $name. Last lines of $log:"; tail -n 15 "$log"; exit 1
    fi
    echo "   done in $((SECONDS - t0)) s"
}

if [[ ! -f "$PRISTINE" ]]; then
    echo "missing $PRISTINE"
    echo "Decrypt your own disc's PS3_GAME/USRDIR/EBOOT.BIN (rpcs3 --decrypt EBOOT.BIN) and put it there."
    exit 1
fi
MD5="$(md5sum_of "$PRISTINE")"
echo "EBOOT.ELF md5 $MD5"

JM="$WORK_DIR/jobmods"
if (( FORCE )) || [[ ! -f "$JM/jobmod_7868e9b847d1_e6D98.bin" ]]; then
    step "carve the SPU job modules" "$LOGS/prepare-jobmods.log" \
        "$PY" -I "$TOOLS/jobmods_carve.py" "$PRISTINE" "$TOOLS/jobmods_extra_funcs.json" "$JM" trailer+0 --write
    if [[ ! -f "$JM/jobmod_7868e9b847d1_e6D98.bin" ]]; then
        echo "the job modules do not match the known 1.00 disc EBOOT (is it BCES01741 1.00, decrypted?)"; exit 1
    fi
fi

PATCHFILES=("$ROOT/patches-rpcs3/ascension-1.00.yml")
[[ -f "$PATCHDIR/patch.yml" ]] && PATCHFILES=("$PATCHDIR/patch.yml" "${PATCHFILES[@]}")
step "patch table" "$LOGS/prepare-patches.log" \
    "$PY" -I "$TOOLS/rpcs3_patch.py" runtime --elf "$PRISTINE" --table "$TABLE" --sites "$SITES" --out "$ALLON" --patches "${PATCHFILES[@]}"

post_lift_hooks() {
    "$PY" "$TOOLS/vram_guard_patch.py" "$RECOMP" &&
    "$PY" "$TOOLS/vram_plan_patch.py" apply "$RECOMP" &&
    "$PY" "$TOOLS/zprepass_patch.py" "$RECOMP" &&
    "$PY" "$TOOLS/texstream_patch.py" "$RECOMP" &&
    "$PY" "$TOOLS/gamelog_patch.py" "$RECOMP" &&
    "$PY" -I "$TOOLS/mksrc.py" "$RECOMP"
}

if (( FORCE )) || [[ ! -f "$RECOMP/ppu_recomp.h" ]]; then
    step "translate the PPU code" "$LOGS/prepare-ppu.log" \
        "$PY" "$KIT/ppu_lifter.py" "$PRISTINE" --functions "$META/functions.json" \
            --hle-stubs "$META/EBOOT.imports.json" --toc 0x81EF60 --code-end 0x62C4CC \
            --chunk-lines 150000 -j "$(cpu_count)" --patch-sites "$SITES" -o "$RECOMP"
    step "post-lift hooks" "$LOGS/prepare-hooks.log" post_lift_hooks
    printf 'runtime:%s:%s' "$MD5" "$(sha1sum_of "$SITES")" > "$RECOMP/.lifted-from"
fi

TMPON="$(mktemp -d)"; TMPORIG="$(mktemp -d)"
trap 'rm -rf "$TMPON" "$TMPORIG"' EXIT
extract_spu() {
    "$PY" "$KIT/extract_spu_images.py" "$ALLON" -o "$TMPON" &&
    "$PY" "$KIT/extract_spu_images.py" "$PRISTINE" -o "$TMPORIG" &&
    "$PY" "$TOOLS/extract_spu_pm.py" "$PRISTINE" "$META/spu/spu_wws_pm_at_0077CA80.elf" \
        --address 0x77CA80 --size 12288 --fnv 0xC8D774963A96DCF2
}
step "extract the SPU programs" "$LOGS/prepare-spu-extract.log" extract_spu
for f in "$TMPON"/*.elf; do
    name="$(basename "$f")"
    cp -f "$f" "$META/spu/$name"
    o="$TMPORIG/$name"
    if [[ -f "$o" ]] && ! cmp -s "$o" "$f"; then
        cp -f "$o" "$META/spu/spu_xorig_${name:4}"
    fi
done
echo "   $(find "$META/spu" -name '*.elf' | wc -l | tr -d ' ') SPU programs in meta/spu"

if (( FORCE )) || [[ ! -f "$SPU/spu_workloads.c" ]]; then
    mkdir -p "$SPU"
    export SPU_LIFT_XREGS=1
    LIFT_JOBMODS_MERGE=1 step "translate the SPU job modules" "$LOGS/prepare-spu-jobmods.log" \
        "$PY" "$KIT/lift_jobmods.py" --jobmods "$JM" --out "$SPU" --register "$SPU/jobmods_register.c" \
            --symbol-prefix ascension --extra-funcs-json "$TOOLS/jobmods_extra_funcs.json"
    step "translate the SPU code fragments" "$LOGS/prepare-spu-fragments.log" \
        "$PY" "$KIT/lift_spu_pic.py" --elf "$PRISTINE" --fragments "$TOOLS/job_fragments.json" \
            --out "$SPU" --register "$SPU/pic_register.c" --symbol-prefix ascension
    step "translate the SPU programs" "$LOGS/prepare-spu-images.log" \
        "$PY" "$KIT/build_spu_workloads.py" --images "$META/spu" --lifted "$SPU" \
            --out "$SPU/spu_workloads.c" --register-fn ascension_spu_register_all --constructor \
            --title ascension --relift --extra-funcs "spu_wws_pm_at_0077CA80=0xA2C,0xA68,0x3368,0x3378"
    unset SPU_LIFT_XREGS
fi
echo "prepared. Next: scripts/apple/build.sh"
