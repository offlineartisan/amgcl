// Direct C++ FFI parity & oracle harness comparing AMGCL's builtin CSR SpMV/residual
// against the verified x86-64 Rattle kernels (`libamgcl_rattle.so`) and an independent
// 80-bit extended-precision (`long double`) reference.

#include <amgcl/backend/builtin.hpp>
#include "amgcl_rattle.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <vector>

namespace {

struct CsrCase {
    std::string name;
    size_t nrows;
    size_t ncols;
    std::vector<uint32_t> ptr;
    std::vector<uint32_t> col;
    std::vector<double>   val;
    std::vector<double>   x;
    std::vector<double>   rhs;
    std::vector<double>   y0;
};

CsrCase make_lengths_0_to_33() {
    CsrCase c;
    c.name = "row_lengths_0_to_33";
    c.nrows = 35; // lengths 0, 0, 1, 2, ..., 33
    c.ncols = 64;
    std::mt19937_64 rng(12345);
    std::uniform_real_distribution<double> dist(-3.5, 3.5);
    c.ptr.push_back(0);
    for (size_t r = 0; r < c.nrows; ++r) {
        size_t len = (r == 0) ? 0 : (r - 1);
        for (size_t k = 0; k < len; ++k) {
            c.col.push_back(static_cast<uint32_t>((r * 7 + k * 5) % c.ncols));
            c.val.push_back(dist(rng));
        }
        c.ptr.push_back(static_cast<uint32_t>(c.col.size()));
    }
    c.x.resize(c.ncols);
    for (size_t i = 0; i < c.ncols; ++i) c.x[i] = dist(rng);
    c.rhs.resize(c.nrows);
    c.y0.resize(c.nrows);
    for (size_t i = 0; i < c.nrows; ++i) {
        c.rhs[i] = dist(rng);
        c.y0[i]  = dist(rng);
    }
    return c;
}

CsrCase make_poisson_3d(int m) {
    CsrCase c;
    c.name = "poisson3d_" + std::to_string(m);
    size_t n = static_cast<size_t>(m) * m * m;
    c.nrows = n;
    c.ncols = n;
    c.ptr.reserve(n + 1);
    c.col.reserve(n * 7);
    c.val.reserve(n * 7);
    c.ptr.push_back(0);
    for (int k = 0; k < m; ++k) {
        for (int j = 0; j < m; ++j) {
            for (int i = 0; i < m; ++i) {
                uint32_t idx = static_cast<uint32_t>((k * m + j) * m + i);
                if (k > 0)     { c.col.push_back(idx - m * m); c.val.push_back(-1.0); }
                if (j > 0)     { c.col.push_back(idx - m);     c.val.push_back(-1.0); }
                if (i > 0)     { c.col.push_back(idx - 1);     c.val.push_back(-1.0); }
                c.col.push_back(idx);                          c.val.push_back(6.0);
                if (i + 1 < m) { c.col.push_back(idx + 1);     c.val.push_back(-1.0); }
                if (j + 1 < m) { c.col.push_back(idx + m);     c.val.push_back(-1.0); }
                if (k + 1 < m) { c.col.push_back(idx + m * m); c.val.push_back(-1.0); }
                c.ptr.push_back(static_cast<uint32_t>(c.col.size()));
            }
        }
    }
    std::mt19937_64 rng(999);
    std::uniform_real_distribution<double> dist(-2.0, 2.0);
    c.x.resize(n);
    c.rhs.resize(n);
    c.y0.resize(n);
    for (size_t i = 0; i < n; ++i) {
        c.x[i]   = dist(rng);
        c.rhs[i] = dist(rng);
        c.y0[i]  = dist(rng);
    }
    return c;
}

CsrCase make_irregular(size_t nrows, size_t ncols, size_t max_row_len, uint64_t seed) {
    CsrCase c;
    c.name = "irregular_" + std::to_string(nrows) + "x" + std::to_string(max_row_len);
    c.nrows = nrows;
    c.ncols = ncols;
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> vdist(-10.0, 10.0);
    std::uniform_int_distribution<size_t> ldist(0, max_row_len);
    std::uniform_int_distribution<uint32_t> cdist(0, static_cast<uint32_t>(ncols - 1));
    c.ptr.reserve(nrows + 1);
    c.ptr.push_back(0);
    for (size_t r = 0; r < nrows; ++r) {
        size_t len = ldist(rng);
        for (size_t k = 0; k < len; ++k) {
            c.col.push_back(cdist(rng));
            c.val.push_back(vdist(rng));
        }
        c.ptr.push_back(static_cast<uint32_t>(c.col.size()));
    }
    c.x.resize(ncols);
    for (size_t i = 0; i < ncols; ++i) c.x[i] = vdist(rng);
    c.rhs.resize(nrows);
    c.y0.resize(nrows);
    for (size_t i = 0; i < nrows; ++i) {
        c.rhs[i] = vdist(rng);
        c.y0[i]  = vdist(rng);
    }
    return c;
}

// Independent extended-precision reference (80-bit long double on x86-64).
void ref_spmv_ld(const CsrCase &c, double alpha, double beta, std::vector<long double> &out) {
    out.resize(c.nrows);
    for (size_t r = 0; r < c.nrows; ++r) {
        long double s = 0.0L;
        for (uint32_t p = c.ptr[r]; p < c.ptr[r + 1]; ++p) {
            s += static_cast<long double>(c.val[p]) * static_cast<long double>(c.x[c.col[p]]);
        }
        if (beta == 0.0) {
            out[r] = static_cast<long double>(alpha) * s;
        } else {
            out[r] = static_cast<long double>(alpha) * s
                   + static_cast<long double>(beta) * static_cast<long double>(c.y0[r]);
        }
    }
}

void ref_resid_ld(const CsrCase &c, std::vector<long double> &out) {
    out.resize(c.nrows);
    for (size_t r = 0; r < c.nrows; ++r) {
        long double s = 0.0L;
        for (uint32_t p = c.ptr[r]; p < c.ptr[r + 1]; ++p) {
            s += static_cast<long double>(c.val[p]) * static_cast<long double>(c.x[c.col[p]]);
        }
        out[r] = static_cast<long double>(c.rhs[r]) - s;
    }
}

uint64_t ulp_diff(double a, double b) {
    if (a == b) return 0;
    uint64_t ua, ub;
    std::memcpy(&ua, &a, sizeof(ua));
    std::memcpy(&ub, &b, sizeof(ub));
    auto to_ord = [](uint64_t u) -> uint64_t {
        return (u & (uint64_t(1) << 63)) ? ~u : (u | (uint64_t(1) << 63));
    };
    uint64_t oa = to_ord(ua), ob = to_ord(ub);
    return (oa > ob) ? (oa - ob) : (ob - oa);
}

struct CompareStats {
    size_t diff_count = 0;
    uint64_t max_ulp = 0;
    double max_abs = 0.0;
    double max_rel = 0.0;
    size_t worst_idx = 0;
    size_t closer_to_ref = 0;
    size_t farther_from_ref = 0;
    long double max_err_a = 0.0L;
    long double max_err_b = 0.0L;
};

CompareStats compare_vecs(
    const std::vector<double> &a,
    const std::vector<double> &b,
    const std::vector<long double> &ref)
{
    CompareStats st;
    for (size_t i = 0; i < a.size(); ++i) {
        if (!std::isfinite(a[i]) || !std::isfinite(b[i])) {
            std::fprintf(stderr, "FAIL: non-finite output at row %zu (a=%g, b=%g)\n", i, a[i], b[i]);
            std::exit(1);
        }
        long double ea = std::fabsl(static_cast<long double>(a[i]) - ref[i]);
        long double eb = std::fabsl(static_cast<long double>(b[i]) - ref[i]);
        if (ea > st.max_err_a) st.max_err_a = ea;
        if (eb > st.max_err_b) st.max_err_b = eb;
        if (a[i] != b[i]) {
            st.diff_count++;
            uint64_t u = ulp_diff(a[i], b[i]);
            if (u > st.max_ulp) st.max_ulp = u;
            double ad = std::fabs(a[i] - b[i]);
            double denom = std::max(1.0, std::fabs(a[i]));
            double rd = ad / denom;
            if (ad > st.max_abs) {
                st.max_abs = ad;
                st.worst_idx = i;
            }
            if (rd > st.max_rel) st.max_rel = rd;
            if (eb < ea) st.closer_to_ref++;
            else if (eb > ea) st.farther_from_ref++;
        }
    }
    return st;
}

bool run_case(const CsrCase &c, double alpha, double beta, FILE *dump_fp) {
    amgcl::backend::crs<double, uint32_t, uint32_t> A(c.nrows, c.ncols, c.ptr, c.col, c.val);

    std::vector<double> y_amgcl = c.y0;
    std::vector<double> y_rbase = c.y0;
    std::vector<double> y_ropt  = c.y0;

    if (beta == 0.0) {
        // Poison output with NaNs to verify beta == 0 never reads y[i].
        const double qnan = std::numeric_limits<double>::quiet_NaN();
        std::fill(y_amgcl.begin(), y_amgcl.end(), qnan);
        std::fill(y_rbase.begin(), y_rbase.end(), qnan);
        std::fill(y_ropt.begin(),  y_ropt.end(),  qnan);
    }

    amgcl::backend::spmv(alpha, A, c.x, beta, y_amgcl);
    amgcl_rattle_csr_spmv_base(
        c.nrows, c.ncols, c.val.size(),
        c.ptr.data(), c.ptr.size(),
        c.col.data(), c.col.size(),
        c.val.data(), c.val.size(),
        c.x.data(),   c.x.size(),
        y_rbase.data(), y_rbase.size(),
        alpha, beta);
    amgcl_rattle_csr_spmv_opt(
        c.nrows, c.ncols, c.val.size(),
        c.ptr.data(), c.ptr.size(),
        c.col.data(), c.col.size(),
        c.val.data(), c.val.size(),
        c.x.data(),   c.x.size(),
        y_ropt.data(), y_ropt.size(),
        alpha, beta);

    if (dump_fp) {
        std::fwrite(y_amgcl.data(), sizeof(double), y_amgcl.size(), dump_fp);
    }

    std::vector<long double> ref;
    ref_spmv_ld(c, alpha, beta, ref);

    auto st_base = compare_vecs(y_amgcl, y_rbase, ref);
    auto st_opt  = compare_vecs(y_amgcl, y_ropt,  ref);

    std::printf("spmv %-20s (a=%5.2f b=%5.2f): "
                "amgcl-vs-rbase diffs=%zu max_ulp=%llu max_rel=%.3e | "
                "amgcl-vs-ropt diffs=%zu max_abs=%.3e max_rel=%.3e closer=%zu farther=%zu "
                "(worst row=%zu: amgcl=%.17g ropt=%.17g ref=%.19Lg)\n",
                c.name.c_str(), alpha, beta,
                st_base.diff_count, (unsigned long long)st_base.max_ulp, st_base.max_rel,
                st_opt.diff_count, st_opt.max_abs, st_opt.max_rel,
                st_opt.closer_to_ref, st_opt.farther_from_ref,
                st_opt.worst_idx,
                c.nrows ? y_amgcl[st_opt.worst_idx] : 0.0,
                c.nrows ? y_ropt[st_opt.worst_idx] : 0.0,
                c.nrows ? ref[st_opt.worst_idx] : 0.0L);

    if (st_base.max_rel > 1e-12 || st_opt.max_rel > 1e-12) {
        std::fprintf(stderr, "FAIL: relative error exceeded bound!\n");
        return false;
    }

#ifdef AMGCL_FFI_EXACT_BASE
    if (st_base.diff_count != 0) {
        std::fprintf(stderr, "FAIL: expected 0 ULP between unmodified amgcl and rattle_base under -ffp-contract=off, got %zu diffs (max_ulp=%llu)\n",
                     st_base.diff_count, (unsigned long long)st_base.max_ulp);
        return false;
    }
#endif

    // Also verify residual
    std::vector<double> r_amgcl(c.nrows, std::numeric_limits<double>::quiet_NaN());
    std::vector<double> r_rbase(c.nrows, std::numeric_limits<double>::quiet_NaN());
    std::vector<double> r_ropt(c.nrows,  std::numeric_limits<double>::quiet_NaN());

    amgcl::backend::residual(c.rhs, A, c.x, r_amgcl);
    amgcl_rattle_csr_residual_base(
        c.nrows, c.ncols, c.val.size(),
        c.ptr.data(), c.ptr.size(),
        c.col.data(), c.col.size(),
        c.val.data(), c.val.size(),
        c.rhs.data(), c.rhs.size(),
        c.x.data(),   c.x.size(),
        r_rbase.data(), r_rbase.size());
    amgcl_rattle_csr_residual_opt(
        c.nrows, c.ncols, c.val.size(),
        c.ptr.data(), c.ptr.size(),
        c.col.data(), c.col.size(),
        c.val.data(), c.val.size(),
        c.rhs.data(), c.rhs.size(),
        c.x.data(),   c.x.size(),
        r_ropt.data(), r_ropt.size());

    if (dump_fp) {
        std::fwrite(r_amgcl.data(), sizeof(double), r_amgcl.size(), dump_fp);
    }

    std::vector<long double> rref;
    ref_resid_ld(c, rref);
    auto rst_base = compare_vecs(r_amgcl, r_rbase, rref);
    auto rst_opt  = compare_vecs(r_amgcl, r_ropt,  rref);

    std::printf("res  %-20s               : "
                "amgcl-vs-rbase diffs=%zu max_ulp=%llu max_rel=%.3e | "
                "amgcl-vs-ropt diffs=%zu max_abs=%.3e max_rel=%.3e closer=%zu farther=%zu\n",
                c.name.c_str(),
                rst_base.diff_count, (unsigned long long)rst_base.max_ulp, rst_base.max_rel,
                rst_opt.diff_count, rst_opt.max_abs, rst_opt.max_rel,
                rst_opt.closer_to_ref, rst_opt.farther_from_ref);

    if (rst_base.max_rel > 1e-12 || rst_opt.max_rel > 1e-12) {
        std::fprintf(stderr, "FAIL: residual relative error exceeded bound!\n");
        return false;
    }
#ifdef AMGCL_FFI_EXACT_BASE
    if (rst_base.diff_count != 0) {
        std::fprintf(stderr, "FAIL: expected 0 ULP residual diff vs rattle_base, got %zu\n", rst_base.diff_count);
        return false;
    }
#endif
    return true;
}

} // namespace

int main(int argc, char **argv) {
    FILE *dump_fp = nullptr;
    if (argc == 3 && std::strcmp(argv[1], "--dump") == 0) {
        dump_fp = std::fopen(argv[2], "wb");
        if (!dump_fp) {
            std::perror("fopen");
            return 2;
        }
    }

    std::vector<CsrCase> cases;
    cases.push_back(make_lengths_0_to_33());
    cases.push_back(make_poisson_3d(16));
    cases.push_back(make_irregular(4096, 4096, 64, 2026));

    bool ok = true;
    for (const auto &c : cases) {
        ok &= run_case(c, 1.0,    0.0,   dump_fp);
        ok &= run_case(c, 2.375, -0.75,  dump_fp);
        ok &= run_case(c, -1.0,   1.0,   dump_fp);
    }

    if (dump_fp) std::fclose(dump_fp);

    if (!ok) return 1;
    std::printf("PASS: direct C++ FFI parity against libamgcl_rattle.so verified.\n");
    return 0;
}
