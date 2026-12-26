#!/usr/bin/env bash
# End-to-end reproducible verification gate for ddemidov/amgcl (rattle-opt + perf/crs-spmv-unroll).
# Zero author-local hardcoded paths: uses REPO_ROOT, RATTLE_DSP (optional override), and
# RATTLE_BAZEL_DISK_CACHE (default: $HOME/.cache/rattle-bazel-disk-cache).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RATTLE_OPT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
REPO_ROOT="$(cd "$RATTLE_OPT_DIR/.." && pwd)"
DISK_CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"
UPSTREAM_REF="${UPSTREAM_REF:-upstream/master}"
TOPIC_REF="${TOPIC_REF:-perf/crs-spmv-unroll}"
BUILD_DIR="$RATTLE_OPT_DIR/build/check"

BAZEL_OVERRIDES=()
if [[ -n "${RATTLE_DSP:-}" ]]; then
    BAZEL_OVERRIDES+=(
        "--override_module=rattle=$RATTLE_DSP/rattle"
        "--override_module=rattle_dsp_proofs=$RATTLE_DSP/proofs"
    )
fi

echo "=== [1/7] Proved Rattle crates (dsp_core, amgcl_base, amgcl_opt, amgcl_bridge, libamgcl_rattle.so) ==="
(
    cd "$RATTLE_OPT_DIR"
    bazel test --disk_cache="$DISK_CACHE" "${BAZEL_OVERRIDES[@]}" \
        @rattle_dsp_proofs//dsp_core:dsp_core_test //base/... //opt/...
    bazel build --disk_cache="$DISK_CACHE" "${BAZEL_OVERRIDES[@]}" \
        //:amgcl_bridge //:libamgcl_rattle.so
    mkdir -p "$RATTLE_OPT_DIR/build"
    cp bazel-bin/libamgcl_rattle.so "$RATTLE_OPT_DIR/build/libamgcl_rattle.so"
    chmod 755 "$RATTLE_OPT_DIR/build/libamgcl_rattle.so"
    bazel shutdown
)

echo "=== [2/7] Axiom, unproved, dup_scan, and objdump audit ==="
if grep -rnE '^\s*axiom\b|proved\s*=\s*False|\bunproved\b' \
    "$RATTLE_OPT_DIR/base" "$RATTLE_OPT_DIR/opt" "$RATTLE_OPT_DIR/src" "$RATTLE_OPT_DIR/proofs"; then
    echo "ERROR: axiom / proved=False / unproved found!" >&2
    exit 1
fi
echo "OK: 0 axioms / unproved / proved=False"

if [[ -n "${RATTLE_DSP:-}" && -f "$RATTLE_DSP/docs/dsp/tools/dup_scan.py" ]]; then
    if python3 "$RATTLE_DSP/docs/dsp/tools/dup_scan.py" --min 2 --extra "$RATTLE_OPT_DIR" | grep -q "DUPLICATE OF dsp_core"; then
        echo "ERROR: dsp_core duplicate detected!" >&2
        exit 1
    fi
    echo "OK: 0 dsp_core duplicates"
fi

if objdump -d "$RATTLE_OPT_DIR/build/libamgcl_rattle.so" \
    | awk '/<amgcl_(base|opt)::csr_(spmv|residual)_(base|opt)>:/,/^$/' | grep -q "ud2"; then
    echo "ERROR: ud2 trap found inside exported Rattle CSR kernels!" >&2
    exit 1
fi
echo "OK: 0 ud2 traps in exported Rattle CSR kernels"

echo "=== [3/7] Direct C++ FFI parity (upstream/master 0 ULP vs rattle_base; topic Regime C vs rattle_opt) ==="
rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR/up/amgcl/backend/detail" "$BUILD_DIR/topic/amgcl/backend/detail" "$BUILD_DIR/topic/tests"
git -C "$REPO_ROOT" show "$UPSTREAM_REF:amgcl/backend/detail/matrix_ops.hpp" \
    > "$BUILD_DIR/up/amgcl/backend/detail/matrix_ops.hpp"
git -C "$REPO_ROOT" show "$TOPIC_REF:amgcl/backend/detail/matrix_ops.hpp" \
    > "$BUILD_DIR/topic/amgcl/backend/detail/matrix_ops.hpp"
git -C "$REPO_ROOT" show "$TOPIC_REF:tests/test_spmv.cpp" \
    > "$BUILD_DIR/topic/tests/test_spmv.cpp"

g++ -O3 -std=c++17 -DAMGCL_NO_BOOST -fno-fast-math -ffp-contract=off -DAMGCL_FFI_EXACT_BASE \
    -I"$BUILD_DIR/up" -I"$REPO_ROOT" -I"$RATTLE_OPT_DIR/include" \
    "$RATTLE_OPT_DIR/harness/test_rattle_ffi.cpp" \
    -L"$RATTLE_OPT_DIR/build" -Wl,-rpath,"$RATTLE_OPT_DIR/build" -lamgcl_rattle \
    -o "$BUILD_DIR/test_ffi_up"
"$BUILD_DIR/test_ffi_up" --dump "$BUILD_DIR/oracle_upstream.bin"
sha256sum "$BUILD_DIR/oracle_upstream.bin"

g++ -O3 -std=c++17 -DAMGCL_NO_BOOST -fno-fast-math -ffp-contract=off \
    -I"$BUILD_DIR/topic" -I"$REPO_ROOT" -I"$RATTLE_OPT_DIR/include" \
    "$RATTLE_OPT_DIR/harness/test_rattle_ffi.cpp" \
    -L"$RATTLE_OPT_DIR/build" -Wl,-rpath,"$RATTLE_OPT_DIR/build" -lamgcl_rattle \
    -o "$BUILD_DIR/test_ffi_topic"
"$BUILD_DIR/test_ffi_topic"

echo "=== [4/7] Native topic branch unit tests (GCC C++11/14/17/OpenMP/-march=native, Clang -O3/-march=native) ==="
for cfg in \
  "g++|-O3 -std=c++11 -DAMGCL_NO_BOOST -Wall -Wextra -Wpedantic -Wno-unknown-pragmas" \
  "g++|-O3 -std=c++14 -DAMGCL_NO_BOOST -Wall -Wextra -Wpedantic -Wno-unknown-pragmas" \
  "g++|-O3 -std=c++17 -DAMGCL_NO_BOOST -fopenmp -Wall -Wextra -Wpedantic" \
  "g++|-O3 -march=native -std=c++17 -DAMGCL_NO_BOOST -fopenmp -Wall -Wextra -Wpedantic" \
  "clang++|-O3 -std=c++17 -DAMGCL_NO_BOOST -Wall -Wextra -Wpedantic -Wno-unknown-pragmas" \
  "clang++|-O3 -march=native -std=c++17 -DAMGCL_NO_BOOST -Wall -Wextra -Wpedantic -Wno-unknown-pragmas"
do
  IFS='|' read -r cxx flags <<< "$cfg"
  if ! command -v "$cxx" >/dev/null 2>&1; then continue; fi
  echo "--- $cxx $flags ---"
  $cxx $flags -I"$BUILD_DIR/topic" -I"$REPO_ROOT" -I"$REPO_ROOT/tests" \
      "$BUILD_DIR/topic/tests/test_spmv.cpp" -o "$BUILD_DIR/t_spmv"
  OMP_NUM_THREADS=4 "$BUILD_DIR/t_spmv"
done

echo "=== [5/7] ASan + UBSan ==="
g++ -O2 -g -std=c++17 -DAMGCL_NO_BOOST -fsanitize=address,undefined -fno-omit-frame-pointer \
    -I"$BUILD_DIR/topic" -I"$REPO_ROOT" -I"$REPO_ROOT/tests" \
    "$BUILD_DIR/topic/tests/test_spmv.cpp" -o "$BUILD_DIR/t_asan"
"$BUILD_DIR/t_asan"

echo "=== [6/7] Cross-arch ARM64 (zig c++ + qemu-aarch64-static, default & -ffp-contract=off) ==="
if command -v zig >/dev/null 2>&1 && command -v qemu-aarch64-static >/dev/null 2>&1; then
    zig c++ -target aarch64-linux-musl -O3 -std=c++17 -DAMGCL_NO_BOOST -fno-fast-math \
        -I"$BUILD_DIR/topic" -I"$REPO_ROOT" -I"$REPO_ROOT/tests" \
        "$BUILD_DIR/topic/tests/test_spmv.cpp" -o "$BUILD_DIR/t_arm64_def"
    qemu-aarch64-static "$BUILD_DIR/t_arm64_def"
    zig c++ -target aarch64-linux-musl -O3 -std=c++17 -DAMGCL_NO_BOOST -fno-fast-math -ffp-contract=off \
        -I"$BUILD_DIR/topic" -I"$REPO_ROOT" -I"$REPO_ROOT/tests" \
        "$BUILD_DIR/topic/tests/test_spmv.cpp" -o "$BUILD_DIR/t_arm64_nc"
    qemu-aarch64-static "$BUILD_DIR/t_arm64_nc"
else
    echo "SKIP: zig or qemu-aarch64-static unavailable"
fi

echo "=== [7/7] Zero Rattle leakage check on topic branch ($TOPIC_REF) ==="
if git -C "$REPO_ROOT" ls-tree -r --name-only "$TOPIC_REF" | grep -E 'rattle_opt|\.rt$|MODULE\.bazel|BUILD\.bazel'; then
    echo "ERROR: Rattle/Bazel artifact leaked onto $TOPIC_REF!" >&2
    exit 1
fi
echo "OK: zero rattle_opt/Bazel files on $TOPIC_REF"
echo "ALL CHECKS PASSED."
