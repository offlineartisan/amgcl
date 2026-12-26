# Flow Ledger: `ddemidov/amgcl` (`rattle-opt`)

## 1. Metadata & Upstream Rules

- **Repository:** `ddemidov/amgcl` (MIT License, root `LICENSE.md` and `amgcl/backend/detail/matrix_ops.hpp`)
- **Base commit (`upstream/master`):** `0fe1ba0` (`Merge pull request #328 from imeerkhurram/fix-pointwise-aggregates`)
- **License & copyleft boundary:** Pure MIT. `rattle-opt` has no copyleft restriction, though it stays local until explicitly requested.
- **AI policy:** None stated. Standard AI disclosure included in PR draft.
- **Issue-first rule:** None stated (`issue_first: false`).
- **PR template / base branch:** No PR template in `.github/`. Base branch: `master`.
- **Tests / changelog / hardware requirements:** Header-only C++11+ library; `CMakeLists.txt` uses `-Wall -Wextra -Wpedantic` (GCC/Clang); tests in `tests/CMakeLists.txt` use Boost.Test when Boost is present, while `-DAMGCL_NO_BOOST` is supported for header-only builds.
- **Overlapping PRs:** None. Only open PR `#289` touches `CMakeLists.txt` Boost policy; recent merged PRs `#321`–`#328` do not touch `amgcl/backend/detail/matrix_ops.hpp`.
- **Host environment:** x86-64 Linux, AMD Ryzen 9 7900X3D 12-Core Processor (AVX2, FMA, AVX-512), GCC 16.2.1 (`g++`), Clang 23.1.5 (`clang++`), Zig 0.17.1 (`zig c++`), `qemu-aarch64-static` 11.1.3, Bazel 8.4.2.

## 2. Step 1: Oracle & Shipped Baseline

- **Jev proof match:** Attempted `jev_proof_match.py` on `matrix_ops.hpp` (scout dossier recorded live match: `cov=1.48`, `fam=csr_dot_linalg (p=0.97)`, `head=2.58`; matched `dsp_core::{valid_csr, u32_at, fir_mac64, fir_mac_fma64, fir_mac_f64x4, fir_mac_fma_f64x4, dot4_fma64, dot4_fma_f64x4, dot_4way_assoc_q, dot_4way_eq_seq_q, load_f64x4, store_f64x4, Near, Estimate}`). Direct inspection of `$RATTLE_DSP/proofs/dsp_core/` confirmed all symbols present.
- *(Oracle digests, independent reference check, baseline `-fstack-usage`, and pinned CPU-0 timings to be recorded below.)*

## 3. Step 2–3: Proved Rattle Crates & Direct FFI

- *(Pending: `//base:amgcl_base`, `//opt:amgcl_opt`, `//:amgcl_bridge`, `//:libamgcl_rattle.so`, `dup_scan.py`, planted-bug check, `objdump`, FFI parity & benchmark.)*

## 4. Step 4: Native C++ Backport & Multi-Target Verification

- *(Pending: Bucket A/B triage, `perf/crs-spmv-unroll` patch & unit test, GCC/Clang matrix, ASan+UBSan, `-fstack-usage`, `zig c++` + `qemu-aarch64-static`, native planted-bug check, complete cost, pinned multi-arm benchmarks.)*

## 5. Step 5: Check Script & PR Draft

- *(Pending: `scripts/bench.sh`, `scripts/check.sh`, `PR_TITLE.txt`, `PR_BODY.md`, `untificate` lint.)*
