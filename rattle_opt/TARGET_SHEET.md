# Target Sheet: `ddemidov/amgcl`

## 1. Repository & Upstream Policy

- **Upstream URL:** `https://github.com/ddemidov/amgcl`
- **Fork URL:** `https://github.com/offlineartisan/amgcl`
- **PR base branch:** `master` (checked via `git branch -r` and recent merged PRs `#315`–`#328`).
- **Branch naming:** Clean topic branch `perf/crs-spmv-unroll` off `upstream/master` (zero `rattle_opt/` files). All Rattle proofs, Bazel configs, FFI harnesses, and ledgers live strictly on local branch `rattle-opt`.
- **Root license & per-file headers:**
  - Root `LICENSE.md`: **MIT License** (`Copyright (c) 2012-2022 Denis Demidov`).
  - Target file `amgcl/backend/detail/matrix_ops.hpp`: **MIT License** (file header lines 5–26).
  - Included headers (`amgcl/backend/interface.hpp`, `amgcl/backend/builtin.hpp`, `amgcl/value_type/interface.hpp`, `amgcl/util.hpp`): **MIT License**.
  - Optional copyleft flags: None in the builtin backend (optional third-party backends like PaStiX/Scotch/Eigen/VexCL/CUDA/HIP are separate and untouched).
  - **Copyleft status:** Pure permissive (MIT). No copyleft boundary triggered.
- **AI policy:** None stated in `README.md`, `CONTRIBUTING` (absent), or `.github/`. Standard AI disclosure applies in any PR description.
- **Issue-first rule:** None stated (`issue_first: false`).
- **Build system & C++ standard:**
  - Header-only C++11+ library (`CMakeLists.txt` requires `cxx_auto_type`, `cxx_range_for`, `cxx_rvalue_references`, `cxx_right_angle_brackets`, `cxx_static_assert`; note `tests/test_static_matrix.cpp` compiles with `-std=c++0x` on GCC/Clang).
  - Compiler warning flags in `CMakeLists.txt`: `-Wall -Wextra -Wpedantic` (GCC), `-Wall -Wextra -Wpedantic -Wno-c99-extensions` (Clang), `/bigobj /wd4715` (MSVC).
  - Optional `-DAMGCL_NO_BOOST` disables `boost/property_tree` and builds cleanly header-only without Boost.
  - Optional OpenMP (`AMGCL_USE_OPENMP=ON` by default in `CMakeLists.txt`, `-fopenmp`).
  - Formatter: No `.clang-format` checked in. Coding style in `amgcl/backend/detail/matrix_ops.hpp` and `builtin.hpp`: 4-space indentation, K&R/mixed braces (`for(...) {`), `typedef` (C++11-compatible), `ptrdiff_t` row indices for OpenMP 2.0/MSVC compatibility, `#pragma omp parallel for` at column 0, `math::zero<V>()` / `math::is_zero(beta)` value-type traits.
- **Work in flight (`gh pr list --repo ddemidov/amgcl --state all --limit 25`):**
  - Open PR `#289`: `CMakeLists.txt` Boost policy only — zero overlap with `matrix_ops.hpp`.
  - Recent merged PRs `#328` (`builtin.hpp` pointwise aggregates), `#327` (`AMGCL_USE_OPENMP`), `#321` (`AMGCL_DETERMINISTIC_REDUCTIONS` in `builtin.hpp` for `inner_product` and `product`), `#315` (HIP backend). None modify `amgcl/backend/detail/matrix_ops.hpp`.
  - **Important note on PR `#321` (`AMGCL_DETERMINISTIC_REDUCTIONS`):** `spmv` and `residual` parallelize across independent rows, so per-row results are already independent of OpenMP thread count! Even with 4-way unrolled accumulation, each row's reduction order is fixed and independent of `omp_get_max_threads()`.

## 2. Intended Execution Environments & Build Matrix

| Target / Preset | Hot-Path Backend | Compiler / Arch | Default FP Contraction | Stack Constraints | Verification Method |
|---|---|---|---|---|---|
| Default CPU (`builtin`, `-O3`) | `amgcl::backend::builtin` (`crs<V,C,P>`) via `matrix_ops.hpp` | GCC 16.2.1 / Clang 23.1.5, x86-64 Linux | `-ffp-contract=fast` (GCC default, no FMA without `-mfma`) / `on` (Clang) | Normal Linux thread stack; OpenMP worker stack (default 2–8 MB) | **Run** (native x86-64) |
| Default CPU + OpenMP (`-O3 -fopenmp`) | `amgcl::backend::builtin` (`crs<V,C,P>`) | GCC 16.2.1 / Clang 23.1.5, x86-64 Linux | Same as above | OpenMP worker stacks (keep frames tiny, `< 256 B`) | **Run** (native x86-64) |
| Native AVX2+FMA (`-O3 -march=native`) | `amgcl::backend::builtin` (`crs<V,C,P>`) AVX2+FMA fast path | GCC 16.2.1 / Clang 23.1.5, x86-64 (Ryzen 9 7900X3D) | FMA active (`__AVX2__ && __FMA__`) | Tiny stack frame (`< 256 B`) | **Run** (native x86-64) |
| C++11 / C++14 / C++17 portability | `amgcl::backend::builtin` | GCC 16.2.1 / Clang 23.1.5 (`-std=c++11/14/17 -Wall -Wextra -Wpedantic`) | Standard | Tiny stack frame | **Run** (native x86-64) |
| Sanitizers (`ASan + UBSan`) | `amgcl::backend::builtin` | GCC / Clang (`-fsanitize=address,undefined`) | Standard | N/A | **Run** (native x86-64) |
| ARM64 Linux (default FP contract & `-ffp-contract=off`) | `amgcl::backend::builtin` portable 4-way unrolled path | `zig c++ 0.17.1 -target aarch64-linux-musl -O3` | `on` (default) and `off` (both checked) | Normal Linux stack | **Run** (emulated via `qemu-aarch64-static`; correctness only, no timing claims) |
| Alternate backends (Eigen, Blaze, CUDA, HIP, VexCL, ViennaCL, MKL, `block_crs`) | Backend's own `spmv_impl` / `residual_impl` | Various | Backend-dependent | N/A | **Not modified** (bypass `matrix_ops.hpp`) |

## 3. Configuration Options

| Option | Default | Effect on output | Effect on speed / memory | Upstream tests that build it |
|---|---|---|---|---|
| `AMGCL_NO_BOOST` | Defined iff Boost absent | Disables `boost::property_tree` runtime params; no numerical change | Faster compile, zero Boost dependency | Standalone builds |
| `AMGCL_USE_OPENMP` / `-fopenmp` | `ON` (when compiler supports OpenMP) | None for `spmv`/`residual` (rows independent) | Multi-threaded row loop | All tests when OpenMP present |
| `AMGCL_DETERMINISTIC_REDUCTIONS` | Undefined | Fixed-block Kahan `inner_product` and `spgemm_saad` | Slightly slower `inner_product` / `product` | `test_deterministic_reductions` |
| `-march=native` / `-mavx2 -mfma` | Off (portable x86-64 `-O3` default) | Enables `__AVX2__ && __FMA__` FMA path (1 rounding per MAC vs 2; Regime C bounded) | Faster inner loop on AVX2+FMA CPUs | User opt-in |
| Value type `V` (`double`, `float`, `std::complex<T>`, `static_matrix<T,N,M>`, `Eigen::Matrix`) | `double` | Type-dependent arithmetic | Fast path applies to `crs<V,C,P>` with scalar `double`/`float` (or arithmetic `V`); non-scalar types (`complex`, `static_matrix`, mixed-size) keep generic `row_iterator` path | `test_solver_builtin`, `test_solver_complex`, `test_static_matrix` |
| Index types `C, P` (`ptrdiff_t`, `int`, `uint32_t`, `size_t`) | `ptrdiff_t, ptrdiff_t` | None | Pointer arithmetic / gather indexing | `test_solver_builtin` tests `(ptrdiff_t, ptrdiff_t)`, `(int, ptrdiff_t)`, `(int, int)`, `(uint32_t, size_t)` |

**Default configuration (headlined first):** `amgcl::backend::builtin<double>` compiled with GCC 16.2.1 `-O3 -std=c++17 -DAMGCL_NO_BOOST` (both single-thread pinned CPU-0 and `-fopenmp`), plus Clang 23.1.5 `-O3` and `-O3 -march=native`.

## 4. Shipped-Build Impact Truth Table

| Target / Component | Executes `matrix_ops.hpp` (`spmv_impl` / `residual_impl`)? | Reaches new `crs<V,C,P>` scalar fast path? |
|---|---|---|
| `amgcl::backend::builtin<double/float, C, P>` (`crs<V,C,P>` with `numa_vector`, `std::vector`, `iterator_range`, raw arrays) | **YES** (96 call sites across `amg.hpp`, Krylov solvers, smoothers, CPR, Schur, MPI) | **YES** |
| `amgcl::backend::builtin<std::complex<T>>` or `builtin<static_matrix<T,N,M>>` | **YES** | **NO** (falls back cleanly to generic `row_iterator` path) |
| Non-`crs` adapters (`crs_tuple`, `block_matrix_adapter`, `complex_adapter`, `reordered_matrix`, `matrix_builder`) | **YES** | **NO** (falls back cleanly to generic `row_iterator` path) |
| `backend::eigen`, `backend::blaze`, `backend::cuda`, `backend::hip`, `backend::vexcl`, `backend::viennacl`, `backend::mkl`, `backend::block_crs` | **NO** (each defines its own `spmv_impl` / `residual_impl`) | **NO** |

## 5. Numerical & Cross-Backend API Contract

- **Precision Regime:** **Regime C** (IEEE-754 binary64/binary32 non-exact FP reassociation).
  - Exact algebraic equivalence over `ℚ`: 4-way striped accumulation equals sequential row summation via `@rattle_dsp_proofs//dsp_core::dot_4way_eq_seq_q` (`((s0 + s1) + (s2 + s3)) + tail == dot_seq_q`).
  - Finite-precision forward-error bound proved via `@rattle_dsp_proofs//dsp_core::Near` / `Estimate` (single-rounding FMA vs unfused multiply-add).
  - **Two references:**
    1. **Previous implementation (compatibility oracle):** Unmodified `amgcl/backend/detail/matrix_ops.hpp` sequential `row_iterator` loop (`sum += val * x[col]`).
    2. **Independent accuracy reference:** Higher-precision reference (`long double` / Python `fractions.Fraction` exact rational arithmetic) computed independently of AMGCL and Rattle.
- **Edge-case contract (must match upstream exactly):**
  - `nrows == 0` or `nnz == 0` (including null `col`/`val` pointers when `nnz == 0`).
  - Empty rows (`ptr[i] == ptr[i+1]`).
  - All row lengths `0..33` (covering 0, 1..3 scalar tail, 4, 5..7, 8, 9..15, 16..33).
  - `beta == 0`: **MUST NOT read `y[i]`** (`y[i] = alpha * sum`, NaN/Inf-safe when `y` contains uninitialized/NaN values!).
  - `beta != 0`: `y[i] = alpha * sum + beta * y[i]`.
  - `alpha == 1`, `alpha == -1`, `alpha == 0`, arbitrary `alpha`/`beta`.
  - Signed and unsigned `C`/`P` (`ptrdiff_t`, `int`, `uint32_t`, `size_t`).
  - Both `Vector1`/`Vector2` types: `numa_vector<V>`, `std::vector<V>`, `amgcl::iterator_range<V*>`, and custom indexable vectors.
  - `residual(rhs, A, x, res)`: `res[i] = rhs[i] - sum` (note: also safe when `rhs` and `res` alias or don't alias, matching upstream).
  - Full `amgcl::make_solver` (AMG + CG / BiCGStab) convergence on 3D Poisson problem.

## 6. Stack Frame Budget

- Measured via `g++ -O3 -std=c++17 -DAMGCL_NO_BOOST -fstack-usage -c` on a minimal TU instantiating `spmv` and `residual` for `crs<double>` and `crs<float>`.
- Hard fail threshold: `> 32 KB` growth (or `> 4 KB` in entry points). Warning threshold: `> 8 KB` growth.
- Target: Zero large stack arrays; registers / local accumulators only (`< 256` bytes per function).

## 7. Role of Rattle on Each Target

- **x86-64 Linux:** Proved `#![total]`, `proved = True`, 0-axiom Rattle crates (`rattle_opt/base/` scalar CSR SpMV and `rattle_opt/opt/` 4-way striped `f64x4` CSR SpMV) compiled to `libamgcl_rattle.so` as verified reference & SIMD ceiling, tested directly via C++ FFI against AMGCL.
- **Native C++ backport (all architectures — x86-64, ARM64, macOS, Windows):** Clean, zero-Rattle header-only C++11+ patch in `amgcl/backend/detail/matrix_ops.hpp` with portable 4-way unrolled accumulation + guarded `#if defined(__AVX2__) && defined(__FMA__)` fast path. Rattle proofs cover only the x86-64 Rattle kernels in `rattle_opt/`, never the C++ backport.
