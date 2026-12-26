# Flow Ledger: `ddemidov/amgcl` (`rattle-opt`)

## 1. Metadata & Upstream Rules

- **Repository:** `ddemidov/amgcl` (MIT License: root `LICENSE.md`, `amgcl/backend/detail/matrix_ops.hpp`, `amgcl/backend/builtin.hpp`, `amgcl/backend/interface.hpp`).
- **Base commit (`upstream/master`):** `0fe1ba0` (`Merge pull request #328 from imeerkhurram/fix-pointwise-aggregates`).
- **Topic branch:** `perf/crs-spmv-unroll` (commit `793eea4`, zero `rattle_opt/` files).
- **License & copyleft boundary:** Pure MIT. No copyleft boundary triggered; `rattle-opt` stays local unless explicitly requested.
- **AI policy:** None stated in repository (`README.md`, `.github/`). Standard AI disclosure included in `PR_BODY.md`.
- **Issue-first rule:** None stated (`issue_first: false`).
- **PR template / base branch:** No PR template in `.github/`. Base branch: `master`.
- **Tests / changelog / hardware requirements:** Header-only C++11+ library; `CMakeLists.txt` enables `-Wall -Wextra -Wpedantic` (GCC/Clang); `tests/CMakeLists.txt` links Boost.Test when Boost is present, while `-DAMGCL_NO_BOOST` builds cleanly header-only without Boost.
- **Overlapping PRs:** None. Only open PR `#289` touches `CMakeLists.txt` Boost policy; recent merged PRs `#321`–`#328` do not touch `amgcl/backend/detail/matrix_ops.hpp`.
- **Host environment:** x86-64 Linux, AMD Ryzen 9 7900X3D 12-Core Processor (AVX2, FMA, AVX-512), GCC 16.2.1 (`g++`), Clang 23.1.5 (`clang++`), Zig 0.17.1 (`zig c++`), `qemu-aarch64-static` 11.1.3, Bazel 8.4.2.

## 2. Step 1: Oracle, Contract & Shipped Baseline

- **Jev proof match:** Live scout match (`cov=1.48`, `fam=csr_dot_linalg p=0.97`, `head=2.58`); matched `@rattle_dsp_proofs//dsp_core::{valid_csr, u32_at, fir_mac64, fir_mac_fma64, fir_mac_f64x4, fir_mac_fma_f64x4, dot4_fma64, dot4_fma_f64x4, dot_4way_assoc_q, dot_4way_eq_seq_q, load_f64x4, store_f64x4, Near, Estimate}`.
- **Precision contract:** Regime C (IEEE-754 binary64/binary32 non-exact FP reassociation).
  - Exact rational equivalence over `ℚ` via `dsp_core::dot_4way_eq_seq_q` (every row length `len = 4*b + rem`).
  - Finite-precision forward-error bounds via `dsp_core::{Near, Estimate}`.
  - Two references: unmodified upstream `matrix_ops.hpp` (compatibility) and independent 80-bit `long double` reference (accuracy).
- **Frozen upstream oracle (`test_rattle_ffi.cpp --dump`, GCC `-O3 -fno-fast-math -ffp-contract=off`):**
  - SHA-256: `5cc32e734ab615beacb3b300c58e4270f9aa5de46f0ac4a909504df5898ad27a`
  - Unmodified upstream vs `rattle_base`: **0 ULP, 0 diffs** across `row_lengths_0_to_33`, `poisson3d_16`, `irregular_4096x64` for all `(alpha, beta)` combinations and `residual`.

## 3. Steps 2–3: Proved Rattle Crates & Direct FFI

- **Proved crates (`#![targets("x86_64-linux")]`, `#![total]`, `proved = True`, 0 axioms, 0 `dsp_core` duplicates):**
  - `@rattle_dsp_proofs//dsp_core:dsp_core_test`: **PASSED**
  - `//base:amgcl_base` & `//base:amgcl_base_test`: **PASSED** — `csr_row_dot_base`, `csr_spmv_base`, `csr_residual_base` reusing `dsp_core::{valid_csr, u32_at, fir_mac64, dot_seq_q}`. Proves `valid_csr` memory safety, `beta == 0` NaN safety, and exact `csr_row_dot64` / `csr_resid64` IEEE-754 postconditions.
  - `//opt:amgcl_opt` & `//opt:amgcl_opt_test`: **PASSED** — `csr_row_dot_opt`, `csr_spmv_opt`, `csr_residual_opt` reusing `dsp_core::{valid_csr, u32_at, load_f64x4, fir_mac_fma_f64x4, fir_mac_fma64, dot_4way_eq_seq_q, Near, Estimate}`.
    - `opt/proofs/Theorems.antt`: proves `csr_row_dot_4way_eq_seq_q` (4-way striped + tail equals `dot_seq_q` over `ℚ` for all row lengths `len`).
    - `opt/proofs/ErrorTheorems.antt`: proves `csr_combine4_near`, `csr_fma_step_canon_near`, and `csr_spmv_epilogue_near` via `Near` / `Estimate`.
  - `//:amgcl_bridge` & `//:libamgcl_rattle.so`: **BUILT** (`rattle_join(o3=True, whole_program=True)`).
- **`dup_scan.py --min 2 --extra rattle_opt`:** **0 duplicates** of `dsp_core`.
- **Axiom check:** **0 axioms**, 0 `proved = False`, 0 `unproved`.
- **`objdump -d` audit (`libamgcl_rattle.so`):**
  - **0 `ud2` traps** inside exported kernels (`amgcl_base::*`, `amgcl_opt::*`).
  - **0 per-row `call` instructions** (inlined row dot loops).
  - Emits packed `vfmadd231pd` + scalar tail `vfmadd231sd`.
- **Rattle planted-bug checks (all rejected by prover, exit 1):**
  1. `base/src/lib.rt`: `fir_mac64(sum, val[p], x[c])` → `fir_mac64(sum, val[p], val[p])` → **REJECTED** (`csr_row_dot_base` goal fails).
  2. `opt/src/lib.rt`: `add64(lanes[2], lanes[3])` → `add64(lanes[2], lanes[2])` → **REJECTED** (`csr_row_dot_opt` proof fails).
  3. `opt/src/lib.rt`: `[x[c0], x[c1], x[c2], x[c3]]` → `[x[c0], x[c1], x[c3], x[c2]]` → **REJECTED** (`csr_row_dot_opt` lane invariant fails).
- **Direct C++ FFI parity (`test_rattle_ffi.cpp`, upstream vs `libamgcl_rattle.so`):**
  - `upstream` vs `rattle_base` (`-ffp-contract=off`): **0 diffs, 0 ULP** on all cases (`spmv` and `residual`).
  - `upstream` vs `rattle_opt` (Regime C): `poisson3d_16` max rel `8.882e-16` (`max_abs 7.105e-15`), `irregular_4096x64` (`a=1,b=0`) max rel `5.684e-14` (`max_abs 3.411e-13`; **1,747 rows closer** to 80-bit `long double` ref vs 1,049 farther).

## 4. Step 4: Native C++ Backport (`perf/crs-spmv-unroll`) & Multi-Target Verification

### 4.1 Optimization Triage
- **Bucket A (backported cleanly to `amgcl/backend/detail/matrix_ops.hpp`):**
  1. Direct raw `A.ptr`/`A.col`/`A.val` pointer dispatch for `crs<V, C, P>` with matching scalar `std::is_arithmetic<V>` types (preserving `row_iterator` fallback for `std::complex`, `static_matrix`, mixed-precision, and non-`crs` adapters).
  2. Portable 4-way unrolled accumulation (`s0..s3`) with parallel 2+1 tail before a balanced tree reduction `(s0 + s1) + (s2 + s3)`, breaking the serial FP latency chain even under default `-O3` without `-mavx2`.
  3. Guarded `#if defined(__AVX2__) && defined(__FMA__)` specialization for `double` (`__m256d`, 4-wide + 2-wide `__m128d` FMA tail + 1 scalar) and `float` (`__m256`, 8-wide + 4-wide `__m128` FMA tail + scalar), constructing `vx` from two 128-bit halves (`_mm256_insertf128_pd/ps`) to avoid slow microcoded `vgatherqpd`/`vgatherdps` on Zen 4 / modern x86-64 CPUs (`0` `vgather` emitted on both GCC and Clang!).
  4. Shared helper across both `spmv_impl::apply` (preserving `beta == 0` NaN-safe branch & OpenMP `#pragma omp parallel for`) and `residual_impl::apply`.
- **Bucket B (Rattle-only, not backported):**
  - Static discharge of `valid_csr` bounds checks and x86-64 machine-code proof verdict (`rattle_opt/` only).

### 4.2 Multi-Target Verification Matrix
| Target / Configuration | Status | Result |
|---|---|---|
| GCC 16.2.1 `-O3 -std=c++11/14/17 -DAMGCL_NO_BOOST -Wall -Wextra -Wpedantic` | **Run** | PASS (0 warnings) |
| GCC 16.2.1 `-O3 -fopenmp` & `-O3 -march=native -fopenmp` (`OMP_NUM_THREADS=4`) | **Run** | PASS (0 warnings) |
| GCC 16.2.1 `-O3 -DAMGCL_DETERMINISTIC_REDUCTIONS -fopenmp` | **Run** | PASS (0 warnings) |
| Clang 23.1.5 `-O3 -std=c++11/14/17` & `-O3 -march=native` (`-Wall -Wextra -Wpedantic`) | **Run** | PASS (0 warnings; Clang OpenMP skipped because host lacks `libomp-dev`) |
| ASan + UBSan (GCC `-O2 -g`, Clang `-O2 -g -march=native`) | **Run** | PASS (0 issues) |
| ARM64 Linux (`zig c++ 0.17.1 -target aarch64-linux-musl -O3`, default & `-ffp-contract=off`) | **Run** (QEMU `qemu-aarch64-static`) | PASS (correctness only; no ARM timing claims) |
| Real ARM / macOS / MSVC / Boost.Test CMake suite | **Not tested** | Host has no Boost headers / macOS / MSVC; `tests/test_spmv.cpp` supports both Boost.Test and `-DAMGCL_NO_BOOST` |

### 4.3 Native Planted-Bug Checks (`tests/test_spmv.cpp`)
All 8 injected bugs caused `tests/test_spmv.cpp` to fail (`RED`) and were restored cleanly:
1. Portable 4-way loop lane-3 corrupted (`col[j+3]` → `col[j+2]`) → **CAUGHT**
2. Portable 2-element tail disabled → **CAUGHT**
3. Portable 1-element tail disabled → **CAUGHT**
4. `beta == 0` NaN-safe guard broken (`!math::is_zero(beta)` → `true`) → **CAUGHT**
5. AVX2 `double` 4-wide lane-3 corrupted (`-march=native`) → **CAUGHT**
6. AVX2 `double` 2-element tail disabled (`-march=native`) → **CAUGHT**
7. AVX2 `float` 8-wide lane-7 corrupted (`-march=native`) → **CAUGHT**
8. AVX2 `float` 4-wide tail FMA skipped (`-march=native`) → **CAUGHT**

### 4.4 Accuracy & Compatibility (Two References, Native Backport vs `rattle_base` / `rattle_opt` / 80-bit `long double`)
- `row_lengths_0_to_33` (`a=1, b=0`): `backport` vs `rattle_base` 16/35 diffs, `max_rel = 1.776e-15`; vs `rattle_opt` 16/35 diffs, `max_abs = 7.105e-15`, `max_rel = 4.663e-15` (9 closer, 7 farther vs 80-bit ref; worst row 31: `backport=53.436636005659402`, `ropt=53.436636005659409`, `ref=53.43663600565940794`).
- `poisson3d_16` (`a=1, b=0`): `backport` vs `rattle_base` 1,852/4,096 diffs, `max_rel = 8.882e-16`; vs `rattle_opt` 1,801 diffs, `max_abs = 3.553e-15`, `max_rel = 1.282e-15`.
- `irregular_4096x64` (`a=1, b=0`): `backport` vs `rattle_base` 2,798/4,096 diffs, `max_rel = 5.367e-14`; vs `rattle_opt` 2,513 diffs, `max_abs = 2.274e-13`, `max_rel = 5.684e-14` (1,346 closer, 1,166 farther vs 80-bit ref; worst row 158: `backport=-713.90256757558825`, `ropt=-713.90256757558848`, `ref=-713.9025675755883643`).

### 4.5 Complete Cost (GCC 16.2.1, x86-64 Linux, Minimal Linked Program Calling 6 Instantiations: `double`/`float` × `spmv(b!=0)` / `spmv(b==0)` / `residual`)
| Metric | `-O3` (upstream → backport) | `-O3 -march=native` (upstream → backport) |
|---|---|---|
| Linked `.text` (`size`) | `2693 B → 4293 B` (`+1600 B`, ~267 B/kernel) | `2621 B → 3848 B` (`+1227 B`, ~205 B/kernel) |
| `.data` / `.bss` | `560 B / 8 B` (unchanged) | `560 B / 8 B` (unchanged) |
| New runtime helpers (`nm -u`) | `0` | `0` |
| Stack frame (`-fstack-usage`) | `32 B → 56 B` (`+24 B`, static) | `double`: `32 B → 48 B` (`+16 B`); `float`: `32 B → 56 B` (`+24 B`) |
| Maintenance (LoC diff) | `amgcl/backend/detail/matrix_ops.hpp`: `+258 / -32`; `tests/test_spmv.cpp`: `+287`; `tests/CMakeLists.txt`: `+1` | Same |

### 4.6 Pinned Multi-Arm Benchmarks (AMD Ryzen 9 7900X3D, x86-64 Linux, Interleaved Medians over 25 Rounds after Warm-up)

#### Single-Thread Pinned CPU-0 (`taskset -c 0`), Default Portable `-O3` (GCC 16.2.1 & Clang 23.1.5)
| Workload | Op | GCC `-O3` up → opt (speedup) | `rbase` / `ropt` (vs GCC up) | Clang `-O3` up → opt (speedup) |
|---|---|---|---|---|
| `galerkin_2048x24` (cache-hot) | `spmv(f64)` | `18.74 → 15.83 µs` (**1.18x**) | `15.60 / 14.32 µs` (1.31x) | `31.65 → 20.47 µs` (**1.55x**) |
| `galerkin_2048x24` | `res (f64)` | `18.58 → 15.16 µs` (**1.23x**) | `15.64 / 14.33 µs` (1.30x) | `29.81 → 20.71 µs` (**1.44x**) |
| `galerkin_2048x24` | `spmv(f32)` | `16.56 → 13.66 µs` (**1.21x**) | — | `27.28 → 19.44 µs` (**1.40x**) |
| `poisson3d_7pt_48` (110k rows, 7 nnz/row) | `spmv(f64)` | `327.98 → 321.59 µs` (**1.02x**) | `434.76 / 316.92 µs` (1.03x) | `597.16 → 430.25 µs` (**1.39x**) |
| `poisson3d_7pt_48` | `res (f64)` | `334.58 → 336.54 µs` (**0.99x**) | `435.77 / 337.70 µs` (0.99x) | `561.78 → 388.54 µs` (**1.45x**) |
| `poisson3d_7pt_48` | `spmv(f32)` | `304.02 → 282.34 µs` (**1.08x**) | — | `463.11 → 378.52 µs` (**1.22x**) |
| `fem3d_27pt_32` (32k rows, 26 nnz/row) | `spmv(f64)` | `299.34 → 228.99 µs` (**1.31x**) | `272.29 / 247.29 µs` (1.21x) | `462.94 → 281.78 µs` (**1.64x**) |
| `fem3d_27pt_32` | `res (f64)` | `302.83 → 242.57 µs` (**1.25x**) | `272.53 / 237.06 µs` (1.28x) | `509.84 → 321.16 µs` (**1.59x**) |
| `fem3d_27pt_32` | `spmv(f32)` | `297.21 → 247.88 µs` (**1.20x**) | — | `568.29 → 341.89 µs` (**1.66x**) |
| `galerkin_8192x48` (8k rows, 48 nnz/row) | `spmv(f64)` | `203.99 → 147.66 µs` (**1.38x**) | `185.67 / 152.62 µs` (1.34x) | `226.01 → 143.71 µs` (**1.57x**) |
| `galerkin_8192x48` | `res (f64)` | `204.24 → 147.42 µs` (**1.39x**) | `186.49 / 146.90 µs` (1.39x) | `227.31 → 137.52 µs` (**1.65x**) |
| `galerkin_8192x48` | `spmv(f32)` | `201.32 → 149.10 µs` (**1.35x**) | — | `223.38 → 150.07 µs` (**1.49x**) |

#### Single-Thread Pinned CPU-0 (`taskset -c 0`), `-O3 -march=native` (AVX2+FMA, Zero `vgather`)
| Workload | Op | GCC `-O3 -march=native` up → opt | Clang `-O3 -march=native` up → opt |
|---|---|---|---|
| `galerkin_2048x24` | `spmv(f64)` / `res(f64)` / `spmv(f32)` | **1.56x / 1.56x / 1.60x** (`27.56→17.67`, `28.15→18.01`, `26.67→16.70 µs`) | **1.23x / 1.20x / 1.02x** (`37.95→30.92`, `37.81→31.38`, `36.95→36.26 µs`) |
| `poisson3d_7pt_48` | `spmv(f64)` / `res(f64)` / `spmv(f32)` | **1.56x / 1.60x / 1.08x** (`592.67→379.83`, `640.32→400.21`, `448.16→413.36 µs`) | **1.34x / 1.47x / 1.15x** (`325.61→242.85`, `356.77→243.46`, `673.50→586.03 µs`) |
| `fem3d_27pt_32` | `spmv(f64)` / `res(f64)` / `spmv(f32)` | **1.69x / 1.67x / 1.52x** (`485.75→287.19`, `489.53→293.69`, `452.87→298.27 µs`) | **1.78x / 1.29x / 1.03x** (`715.69→402.91`, `530.10→410.23`, `512.02→496.63 µs`) |
| `galerkin_8192x48` | `spmv(f64)` / `res(f64)` / `spmv(f32)` | **1.65x / 1.66x / 1.74x** (`215.17→130.33`, `218.31→131.83`, `210.63→120.85 µs`) | **2.06x / 2.10x / 1.17x** (`383.12→185.71`, `392.02→186.27`, `327.89→281.32 µs`) |

#### Pinned 4-Thread OpenMP (`OMP_NUM_THREADS=4 OMP_PROC_BIND=close taskset -c 0-3`, GCC 16.2.1)
| Workload | Op | GCC `-O3 -fopenmp` up → opt | GCC `-O3 -march=native -fopenmp` up → opt |
|---|---|---|---|
| `galerkin_2048x24` | `spmv(f64)` / `res(f64)` / `spmv(f32)` | **1.15x / 1.20x / 1.16x** (`9.02→7.84`, `9.28→7.73`, `9.71→8.34 µs`) | **1.42x / 1.39x / 1.56x** (`5.61→3.96`, `8.62→6.19`, `10.13→6.50 µs`) |
| `poisson3d_7pt_48` | `spmv(f64)` / `res(f64)` / `spmv(f32)` | **0.96x / 0.94x / 1.06x** (`173.30→179.82`, `176.41→187.72`, `144.18→135.80 µs`) | **1.39x / 1.31x / 1.18x** (`99.47→71.65`, `131.27→99.86`, `101.29→85.62 µs`) |
| `fem3d_27pt_32` | `spmv(f64)` / `res(f64)` / `spmv(f32)` | **1.20x / 1.16x / 1.24x** (`146.49→121.90`, `147.42→127.53`, `120.79→97.17 µs`) | **1.51x / 1.48x / 1.53x** (`80.16→53.18`, `85.28→57.52`, `74.46→48.60 µs`) |
| `galerkin_8192x48` | `spmv(f64)` / `res(f64)` / `spmv(f32)` | **2.12x / 2.00x / 1.36x** (`64.50→30.45`, `62.90→31.39`, `41.07→30.09 µs`) | **1.62x / 1.47x / 1.83x** (`42.91→26.50`, `53.99→36.63`, `52.96→29.00 µs`) |

#### End-to-End 3D Poisson AMG+CG Solve (`32^3 = 32,768` DoFs, Smoothed Aggregation + SPAI0 + CG, 13 Iters, `err = 3.382e-09`, Pinned CPU-0)
- `GCC -O3`: `13.247 ms → 13.734 ms` (0.96x; 7-pt fine grid has only 7 nnz/row, portable GCC `-O3` without FMA)
- `GCC -O3 -march=native`: `12.801 ms → 10.950 ms` (**1.17x** end-to-end speedup)
- `Clang -O3`: `12.299 ms → 10.713 ms` (**1.15x** end-to-end speedup)

## 5. Step 5: Reproducible Scripts & PR Draft

- `rattle_opt/scripts/bench.sh` & `rattle_opt/scripts/check.sh`: executable, zero author-local hardcoded paths.
- `rattle_opt/PR_TITLE.txt` & `rattle_opt/PR_BODY.md`: drafted per `rattlecage-pr` §2 and linted with `untificate`.
