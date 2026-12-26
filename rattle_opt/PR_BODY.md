> **AI disclosure:** AI agents wrote this patch, its tests and this description, working under my direction.

This patch speeds up `spmv` and `residual` for scalar `crs<double>` and `crs<float>` matrices in `amgcl::backend::builtin`. On an AMD Ryzen 9 7900X3D, `spmv` and `residual` run 1.18x to 1.39x faster under default GCC `-O3` on 24 to 48 nnz/row matrices, 1.39x to 1.66x faster under Clang `-O3`, and 1.56x to 2.10x faster under `-O3 -march=native`.

## What users get

We measured against unmodified `master` on x86-64 Linux (AMD Ryzen 9 7900X3D, GCC 16.2.1 and Clang 23.1.5, `-DAMGCL_NO_BOOST`). Every timing below is the interleaved median over 25 rounds after warm-up on `amgcl::backend::builtin<double>` and `builtin<float>`.

### Default portable `-O3` (pinned single-thread CPU-0)

| Workload | Op | GCC 16.2.1 `-O3` | Clang 23.1.5 `-O3` |
|---|---|---|---|
| `galerkin_2048x24` (cache-hot, 24 nnz/row) | `spmv` (`double` / `float`) | `18.74 -> 15.83 us` (1.18x) / `16.56 -> 13.66 us` (1.21x) | `31.65 -> 20.47 us` (1.55x) / `27.28 -> 19.44 us` (1.40x) |
| `galerkin_2048x24` | `residual` (`double`) | `18.58 -> 15.16 us` (1.23x) | `29.81 -> 20.71 us` (1.44x) |
| `poisson3d_7pt_48` (110k rows, 7 nnz/row) | `spmv` (`double` / `float`) | `327.98 -> 321.59 us` (1.02x) / `304.02 -> 282.34 us` (1.08x) | `597.16 -> 430.25 us` (1.39x) / `463.11 -> 378.52 us` (1.22x) |
| `poisson3d_7pt_48` | `residual` (`double`) | `334.58 -> 336.54 us` (0.99x) | `561.78 -> 388.54 us` (1.45x) |
| `fem3d_27pt_32` (32k rows, 26 nnz/row) | `spmv` (`double` / `float`) | `299.34 -> 228.99 us` (1.31x) / `297.21 -> 247.88 us` (1.20x) | `462.94 -> 281.78 us` (1.64x) / `568.29 -> 341.89 us` (1.66x) |
| `fem3d_27pt_32` | `residual` (`double`) | `302.83 -> 242.57 us` (1.25x) | `509.84 -> 321.16 us` (1.59x) |
| `galerkin_8192x48` (8k rows, 48 nnz/row) | `spmv` (`double` / `float`) | `203.99 -> 147.66 us` (1.38x) / `201.32 -> 149.10 us` (1.35x) | `226.01 -> 143.71 us` (1.57x) / `223.38 -> 150.07 us` (1.49x) |
| `galerkin_8192x48` | `residual` (`double`) | `204.24 -> 147.42 us` (1.39x) | `227.31 -> 137.52 us` (1.65x) |

### Additional configurations

- **GCC 16.2.1 `-O3 -fopenmp` (4 pinned threads, `OMP_PROC_BIND=close`):** `galerkin_2048x24` runs 1.15x to 1.20x faster, and `fem3d_27pt_32` runs 1.16x to 1.24x faster. `galerkin_8192x48` runs 2.12x faster on `spmv` (`64.50 -> 30.45 us`) and 2.00x faster on `residual` (`62.90 -> 31.39 us`). On 7-nnz/row `poisson3d_7pt_48` without FMA, `double` sits near parity (`173.30 -> 179.82 us`, 0.96x), while `float` runs 1.06x faster.
- **AVX2+FMA (`-O3 -march=native`, pinned single-thread CPU-0):** GCC speeds up every workload by 1.56x to 1.69x on `double` and 1.08x to 1.74x on `float`. Clang speeds up `double` by 1.20x to 2.10x and `float` by 1.02x to 1.17x. With 4 pinned OpenMP threads under GCC `-O3 -march=native -fopenmp`, all workloads speed up by 1.18x to 1.83x (`poisson3d_7pt_48` `99.47 -> 71.65 us`, 1.39x, `fem3d_27pt_32` `80.16 -> 53.18 us`, 1.51x, `galerkin_8192x48` `42.91 -> 26.50 us`, 1.62x).
- **End-to-end 3D Poisson AMG+CG solve (`32^3 = 32,768` DoFs, 13 iterations, `err = 3.382e-09`, pinned CPU-0):** GCC `-O3 -march=native` drops from `12.801` to `10.950 ms` (1.17x). Clang `-O3` drops from `12.299` to `10.713 ms` (1.15x). Portable GCC `-O3` runs `13.247 -> 13.734 ms` (0.96x) because the fine grid has 7 nnz/row and no FMA.
- **Who sees no change:** `std::complex`, `static_matrix`, mixed scalar/non-scalar operations, and non-`crs` adapters keep their existing paths. Alternate backends (`eigen`, `blaze`, `cuda`, `hip`, `vexcl`, `viennacl`, `mkl`, `block_crs`) bypass `matrix_ops.hpp`.
- **Complete cost (minimal GCC 16.2.1 binary instantiating all 6 `double` and `float` kernels):**
  - Linked `.text` grows from `2693` to `4293 B` (`+1600 B`) at `-O3`, and from `2621` to `3848 B` (`+1227 B`) at `-O3 -march=native`. `.data` and `.bss` do not change.
  - Runtime helpers (`nm -u`): 0 added symbols.
  - Stack frames (`-fstack-usage`): `32 -> 56 B` (`+24 B`, static) at `-O3`. At `-O3 -march=native`, `double` uses `48 B` (`+16 B`) and `float` uses `56 B` (`+24 B`).
  - Code diff: `+258 / -32` lines in `amgcl/backend/detail/matrix_ops.hpp`, `+287` lines in `tests/test_spmv.cpp`, `+1` line in `tests/CMakeLists.txt`.

## What changed

- `amgcl/backend/detail/matrix_ops.hpp`:
  - Dispatches `spmv_impl::apply` and `residual_impl::apply` to `detail::crs_row_dot_impl` when the matrix is `amgcl::backend::crs<V, C, P>` with a matching arithmetic scalar `V`. Non-scalar types and other adapters stay on the existing `row_iterator` loop.
  - Reads `A.ptr`, `A.col`, and `A.val` directly. Unrolls row accumulation 4-way with a 2+1 parallel tail and balanced sum `(s0 + s1) + (s2 + s3)`. This breaks the serial FP latency chain while preserving `beta == 0` NaN safety and OpenMP row parallelism.
  - Adds a `#if defined(__AVX2__) && defined(__FMA__)` path for `double` (4-wide + 2-wide tail) and `float` (8-wide + 4-wide tail). It packs `x` lanes from two 128-bit halves (`_mm256_insertf128_pd`/`ps`) so compilers do not emit slow hardware `vgather` instructions.
  - Reached by all `amgcl::backend::spmv` and `amgcl::backend::residual` callers in `amg.hpp`, Krylov solvers, smoothers, preconditioners, and MPI `distributed_matrix` under `backend::builtin`.
- `tests/test_spmv.cpp` & `tests/CMakeLists.txt`:
  - Tests empty matrices, empty rows, every row length `0..33`, `beta == 0` with NaN-filled output, arbitrary `alpha`/`beta`, and `residual` (distinct and in-place).
  - Covers all four `(C, P)` index types, `std::vector`, `numa_vector`, `iterator_range`, `double`, `float`, `std::complex`/`static_matrix`/`crs_tuple` fallbacks, and 3D Poisson AMG+CG / AMG+BiCGStab solves.
  - Builds under Boost.Test via CMake and standalone with `-DAMGCL_NO_BOOST`.

## Testing

4-way accumulation reassociates floating-point additions, and the AVX2+FMA path uses single-rounding FMA. Outputs can therefore differ in the last bits from sequential left-to-right summation.

Compared against unmodified `master` and an independent 80-bit `long double` reference (GCC `-O3 -fno-fast-math -ffp-contract=off`):
- `row_lengths_0_to_33` (`a=1, b=0`): 16/35 outputs differed, max abs diff `7.105e-15`, max rel diff `1.776e-15`. Nine moved closer to the 80-bit reference and 7 moved farther (worst row 31: `53.436636005659402` vs upstream `53.436636005659409`, 80-bit ref `53.43663600565940794`).
- `poisson3d_16` (`a=1, b=0`): 1,852/4,096 outputs differed, max abs diff `3.553e-15`, max rel diff `8.882e-16`.
- `irregular_4096x64` (`a=1, b=0`): 2,798/4,096 outputs differed, max abs diff `2.274e-13`, max rel diff `5.367e-14`. Of those, 1,346 moved closer to the 80-bit reference and 1,166 moved farther.
- Row sums stay independent of OpenMP thread count (`AMGCL_DETERMINISTIC_REDUCTIONS` tested and passing).

Configurations checked:
- **Run (x86-64 Linux, GCC 16.2.1):** `-O3` with `-std=c++11`, `-std=c++14`, `-std=c++17`, `-fopenmp` (`OMP_NUM_THREADS=4`), `-march=native -fopenmp`, and `-DAMGCL_DETERMINISTIC_REDUCTIONS -fopenmp` (0 warnings under `-Wall -Wextra -Wpedantic`), plus ASan+UBSan.
- **Run (x86-64 Linux, Clang 23.1.5):** `-O3` with `-std=c++11`, `-std=c++14`, `-std=c++17`, `-march=native`, and ASan+UBSan (0 warnings).
- **Run (emulated ARM64 Linux, correctness only):** `zig c++ 0.17.1 -target aarch64-linux-musl -O3 -std=c++17 -DAMGCL_NO_BOOST` under `qemu-aarch64-static`, both default FP contraction and `-ffp-contract=off`.
- **Not tested:** Boost.Test CMake build (Boost headers are absent on this host), macOS/Apple Silicon, and Windows/MSVC.

Command to rerun standalone without Boost:

```sh
g++ -O3 -std=c++17 -DAMGCL_NO_BOOST -fopenmp -Wall -Wextra -Wpedantic -I. tests/test_spmv.cpp -o /tmp/test_spmv && /tmp/test_spmv
```

## Proof

> **Proof scope:** the proofs cover our separate Rattle kernels, not this patch.

Separate local Rattle reference crates (`amgcl_base` and `amgcl_opt`) model scalar and 4-way striped `f64x4` FMA CSR SpMV/residual over `valid_csr` indices with 0 axioms. They prove bounds-check-free memory safety, exact rational equality between 4-way striped + tail row summation and sequential `dot_seq_q` for all row lengths (`csr_row_dot_4way_eq_seq_q`), and `Near`/`Estimate` forward-error bounds (`csr_combine4_near`, `csr_fma_step_canon_near`, `csr_spmv_epilogue_near`). Those proof crates stay on a local-only branch and are not published with this PR.
