// Pinned CPU benchmark comparing AMGCL's builtin CSR SpMV/residual against
// verified Rattle FFI kernels (`rattle_base` and `rattle_opt`).

#include <amgcl/backend/builtin.hpp>
#include "amgcl_rattle.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

namespace {

struct BenchMatrix {
    std::string name;
    size_t nrows;
    size_t ncols;
    std::vector<uint32_t> ptr;
    std::vector<uint32_t> col;
    std::vector<double>   val;
    std::vector<double>   x;
    std::vector<double>   rhs;
};

BenchMatrix make_poisson_7pt(int m) {
    BenchMatrix bm;
    bm.name = "poisson3d_7pt_" + std::to_string(m);
    size_t n = static_cast<size_t>(m) * m * m;
    bm.nrows = bm.ncols = n;
    bm.ptr.reserve(n + 1);
    bm.col.reserve(n * 7);
    bm.val.reserve(n * 7);
    bm.ptr.push_back(0);
    for (int k = 0; k < m; ++k) {
        for (int j = 0; j < m; ++j) {
            for (int i = 0; i < m; ++i) {
                uint32_t idx = static_cast<uint32_t>((k * m + j) * m + i);
                if (k > 0)     { bm.col.push_back(idx - m * m); bm.val.push_back(-1.0); }
                if (j > 0)     { bm.col.push_back(idx - m);     bm.val.push_back(-1.0); }
                if (i > 0)     { bm.col.push_back(idx - 1);     bm.val.push_back(-1.0); }
                bm.col.push_back(idx);                          bm.val.push_back(6.0);
                if (i + 1 < m) { bm.col.push_back(idx + 1);     bm.val.push_back(-1.0); }
                if (j + 1 < m) { bm.col.push_back(idx + m);     bm.val.push_back(-1.0); }
                if (k + 1 < m) { bm.col.push_back(idx + m * m); bm.val.push_back(-1.0); }
                bm.ptr.push_back(static_cast<uint32_t>(bm.col.size()));
            }
        }
    }
    std::mt19937_64 rng(42);
    std::uniform_real_distribution<double> dist(-1.0, 1.0);
    bm.x.resize(n);
    bm.rhs.resize(n);
    for (size_t i = 0; i < n; ++i) { bm.x[i] = dist(rng); bm.rhs[i] = dist(rng); }
    return bm;
}

BenchMatrix make_stencil_27pt(int m) {
    BenchMatrix bm;
    bm.name = "fem3d_27pt_" + std::to_string(m);
    size_t n = static_cast<size_t>(m) * m * m;
    bm.nrows = bm.ncols = n;
    bm.ptr.reserve(n + 1);
    bm.col.reserve(n * 27);
    bm.val.reserve(n * 27);
    bm.ptr.push_back(0);
    for (int k = 0; k < m; ++k) {
        for (int j = 0; j < m; ++j) {
            for (int i = 0; i < m; ++i) {
                for (int dk = -1; dk <= 1; ++dk) {
                    int nk = k + dk;
                    if (nk < 0 || nk >= m) continue;
                    for (int dj = -1; dj <= 1; ++dj) {
                        int nj = j + dj;
                        if (nj < 0 || nj >= m) continue;
                        for (int di = -1; di <= 1; ++di) {
                            int ni = i + di;
                            if (ni < 0 || ni >= m) continue;
                            uint32_t col = static_cast<uint32_t>((nk * m + nj) * m + ni);
                            double w = (di == 0 && dj == 0 && dk == 0) ? 26.0 : -1.0;
                            bm.col.push_back(col);
                            bm.val.push_back(w);
                        }
                    }
                }
                bm.ptr.push_back(static_cast<uint32_t>(bm.col.size()));
            }
        }
    }
    std::mt19937_64 rng(43);
    std::uniform_real_distribution<double> dist(-1.0, 1.0);
    bm.x.resize(n);
    bm.rhs.resize(n);
    for (size_t i = 0; i < n; ++i) { bm.x[i] = dist(rng); bm.rhs[i] = dist(rng); }
    return bm;
}

BenchMatrix make_coarse_galerkin(size_t nrows, size_t nnz_per_row) {
    BenchMatrix bm;
    bm.name = "coarse_galerkin_" + std::to_string(nrows) + "x" + std::to_string(nnz_per_row);
    bm.nrows = bm.ncols = nrows;
    bm.ptr.reserve(nrows + 1);
    bm.col.reserve(nrows * nnz_per_row);
    bm.val.reserve(nrows * nnz_per_row);
    std::mt19937_64 rng(44);
    std::uniform_real_distribution<double> vdist(-1.0, 1.0);
    bm.ptr.push_back(0);
    for (size_t r = 0; r < nrows; ++r) {
        size_t base = (r > nnz_per_row / 2) ? (r - nnz_per_row / 2) : 0;
        if (base + nnz_per_row > nrows) base = nrows - nnz_per_row;
        for (size_t k = 0; k < nnz_per_row; ++k) {
            bm.col.push_back(static_cast<uint32_t>(base + k));
            bm.val.push_back(vdist(rng));
        }
        bm.ptr.push_back(static_cast<uint32_t>(bm.col.size()));
    }
    bm.x.resize(nrows);
    bm.rhs.resize(nrows);
    for (size_t i = 0; i < nrows; ++i) { bm.x[i] = vdist(rng); bm.rhs[i] = vdist(rng); }
    return bm;
}

template <class Fn>
double median_us(Fn &&fn, int warmup, int rounds, int inner_iters) {
    for (int i = 0; i < warmup; ++i) fn();
    std::vector<double> times;
    times.reserve(rounds);
    for (int r = 0; r < rounds; ++r) {
        auto t0 = std::chrono::steady_clock::now();
        for (int k = 0; k < inner_iters; ++k) fn();
        auto t1 = std::chrono::steady_clock::now();
        double us = std::chrono::duration<double, std::micro>(t1 - t0).count() / inner_iters;
        times.push_back(us);
    }
    std::sort(times.begin(), times.end());
    return times[times.size() / 2];
}

void bench_one(const BenchMatrix &bm, int inner_iters, int rounds) {
    // Use default ptrdiff_t indices (standard amgcl::backend::builtin<double>) for AMGCL arm
    std::vector<ptrdiff_t> ptr_p(bm.ptr.begin(), bm.ptr.end());
    std::vector<ptrdiff_t> col_p(bm.col.begin(), bm.col.end());
    amgcl::backend::crs<double, ptrdiff_t, ptrdiff_t> A_def(bm.nrows, bm.ncols, ptr_p, col_p, bm.val);
    amgcl::backend::crs<double, uint32_t, uint32_t>   A_u32(bm.nrows, bm.ncols, bm.ptr, bm.col, bm.val);

    amgcl::backend::numa_vector<double> x_numa(bm.x);
    amgcl::backend::numa_vector<double> rhs_numa(bm.rhs);
    amgcl::backend::numa_vector<double> y_numa(bm.nrows);
    std::vector<double> y_vec(bm.nrows, 0.0);

    volatile double sink = 0.0;

    auto t_amgcl_def = median_us([&]() {
        amgcl::backend::spmv(1.0, A_def, x_numa, 0.0, y_numa);
        sink += y_numa[0];
    }, 5, rounds, inner_iters);

    auto t_amgcl_u32 = median_us([&]() {
        amgcl::backend::spmv(1.0, A_u32, bm.x, 0.0, y_vec);
        sink += y_vec[0];
    }, 5, rounds, inner_iters);

    auto t_amgcl_res = median_us([&]() {
        amgcl::backend::residual(rhs_numa, A_def, x_numa, y_numa);
        sink += y_numa[0];
    }, 5, rounds, inner_iters);

    auto t_rbase = median_us([&]() {
        amgcl_rattle_csr_spmv_base(
            bm.nrows, bm.ncols, bm.val.size(),
            bm.ptr.data(), bm.ptr.size(),
            bm.col.data(), bm.col.size(),
            bm.val.data(), bm.val.size(),
            bm.x.data(),   bm.x.size(),
            y_vec.data(),  y_vec.size(),
            1.0, 0.0);
        sink += y_vec[0];
    }, 5, rounds, inner_iters);

    auto t_ropt = median_us([&]() {
        amgcl_rattle_csr_spmv_opt(
            bm.nrows, bm.ncols, bm.val.size(),
            bm.ptr.data(), bm.ptr.size(),
            bm.col.data(), bm.col.size(),
            bm.val.data(), bm.val.size(),
            bm.x.data(),   bm.x.size(),
            y_vec.data(),  y_vec.size(),
            1.0, 0.0);
        sink += y_vec[0];
    }, 5, rounds, inner_iters);

    (void)sink;
    std::printf("%-28s rows=%7zu nnz=%7zu | amgcl(ptrdiff)=%8.2f us  amgcl(u32)=%8.2f us  amgcl_res=%8.2f us | rbase=%8.2f us  ropt=%8.2f us (ropt/amgcl_u32=%.2fx)\n",
                bm.name.c_str(), bm.nrows, bm.val.size(),
                t_amgcl_def, t_amgcl_u32, t_amgcl_res, t_rbase, t_ropt, t_amgcl_u32 / t_ropt);
}

} // namespace

int main() {
    const int rounds = 25;
    std::printf("=== AMGCL CSR SpMV Benchmark (rounds=%d) ===\n", rounds);
    bench_one(make_coarse_galerkin(2048, 24),   100, rounds); // cache-hot small
    bench_one(make_poisson_7pt(48),              10, rounds); // 110k rows, 7 nnz/row
    bench_one(make_stencil_27pt(32),             10, rounds); // 32k rows, 26 nnz/row
    bench_one(make_coarse_galerkin(8192, 48),    20, rounds); // 8k rows, 48 nnz/row
    return 0;
}
