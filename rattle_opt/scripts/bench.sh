#!/usr/bin/env bash
# Portable pinned multi-arm CSR SpMV & residual benchmark for ddemidov/amgcl.
# Compares upstream/master, perf/crs-spmv-unroll (native C++ backport),
# rattle_base FFI, and rattle_opt FFI interleaved in one process.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RATTLE_OPT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
REPO_ROOT="$(cd "$RATTLE_OPT_DIR/.." && pwd)"
BUILD_DIR="$RATTLE_OPT_DIR/build/bench"
LIB_DIR="$RATTLE_OPT_DIR/build"
UPSTREAM_REF="${UPSTREAM_REF:-upstream/master}"
TOPIC_REF="${TOPIC_REF:-perf/crs-spmv-unroll}"

if [[ ! -f "$LIB_DIR/libamgcl_rattle.so" ]]; then
    if [[ -f "$RATTLE_OPT_DIR/bazel-bin/libamgcl_rattle.so" ]]; then
        mkdir -p "$LIB_DIR"
        cp "$RATTLE_OPT_DIR/bazel-bin/libamgcl_rattle.so" "$LIB_DIR/libamgcl_rattle.so"
        chmod 755 "$LIB_DIR/libamgcl_rattle.so"
    else
        echo "ERROR: libamgcl_rattle.so not found; run scripts/check.sh or bazel build //:libamgcl_rattle.so first." >&2
        exit 1
    fi
fi

rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR/up/amgcl/backend/detail" "$BUILD_DIR/opt/amgcl/backend/detail"
git -C "$REPO_ROOT" show "$UPSTREAM_REF:amgcl/backend/detail/matrix_ops.hpp" \
    > "$BUILD_DIR/up/amgcl/backend/detail/matrix_ops.hpp"
git -C "$REPO_ROOT" show "$TOPIC_REF:amgcl/backend/detail/matrix_ops.hpp" \
    > "$BUILD_DIR/opt/amgcl/backend/detail/matrix_ops.hpp"

cat > "$BUILD_DIR/arm_up.cpp" <<'EOF'
#include <amgcl/backend/builtin.hpp>
void run_up_spmv_d(double a, const amgcl::backend::crs<double> &A,
                   const amgcl::backend::numa_vector<double> &x, double b,
                   amgcl::backend::numa_vector<double> &y) {
    amgcl::backend::spmv(a, A, x, b, y);
}
void run_up_res_d(const amgcl::backend::numa_vector<double> &rhs,
                  const amgcl::backend::crs<double> &A,
                  const amgcl::backend::numa_vector<double> &x,
                  amgcl::backend::numa_vector<double> &res) {
    amgcl::backend::residual(rhs, A, x, res);
}
void run_up_spmv_f(float a, const amgcl::backend::crs<float> &A,
                   const amgcl::backend::numa_vector<float> &x, float b,
                   amgcl::backend::numa_vector<float> &y) {
    amgcl::backend::spmv(a, A, x, b, y);
}
EOF

cat > "$BUILD_DIR/arm_opt.cpp" <<'EOF'
#include <amgcl/backend/builtin.hpp>
void run_opt_spmv_d(double a, const amgcl::backend::crs<double> &A,
                    const amgcl::backend::numa_vector<double> &x, double b,
                    amgcl::backend::numa_vector<double> &y) {
    amgcl::backend::spmv(a, A, x, b, y);
}
void run_opt_res_d(const amgcl::backend::numa_vector<double> &rhs,
                   const amgcl::backend::crs<double> &A,
                   const amgcl::backend::numa_vector<double> &x,
                   amgcl::backend::numa_vector<double> &res) {
    amgcl::backend::residual(rhs, A, x, res);
}
void run_opt_spmv_f(float a, const amgcl::backend::crs<float> &A,
                    const amgcl::backend::numa_vector<float> &x, float b,
                    amgcl::backend::numa_vector<float> &y) {
    amgcl::backend::spmv(a, A, x, b, y);
}
EOF

cat > "$BUILD_DIR/driver.cpp" <<'EOF'
#include <amgcl/backend/builtin.hpp>
#include "amgcl_rattle.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

void run_up_spmv_d(double, const amgcl::backend::crs<double>&,
                   const amgcl::backend::numa_vector<double>&, double,
                   amgcl::backend::numa_vector<double>&);
void run_up_res_d(const amgcl::backend::numa_vector<double>&,
                  const amgcl::backend::crs<double>&,
                  const amgcl::backend::numa_vector<double>&,
                  amgcl::backend::numa_vector<double>&);
void run_up_spmv_f(float, const amgcl::backend::crs<float>&,
                   const amgcl::backend::numa_vector<float>&, float,
                   amgcl::backend::numa_vector<float>&);
void run_opt_spmv_d(double, const amgcl::backend::crs<double>&,
                    const amgcl::backend::numa_vector<double>&, double,
                    amgcl::backend::numa_vector<double>&);
void run_opt_res_d(const amgcl::backend::numa_vector<double>&,
                   const amgcl::backend::crs<double>&,
                   const amgcl::backend::numa_vector<double>&,
                   amgcl::backend::numa_vector<double>&);
void run_opt_spmv_f(float, const amgcl::backend::crs<float>&,
                    const amgcl::backend::numa_vector<float>&, float,
                    amgcl::backend::numa_vector<float>&);

struct MatData {
    std::string name;
    size_t n;
    std::vector<uint32_t> ptr, col;
    std::vector<double> val, x, rhs;
};

static MatData make_7pt(int m) {
    MatData M; M.name = "poisson3d_7pt_" + std::to_string(m);
    size_t n = size_t(m)*m*m; M.n = n; M.ptr.push_back(0);
    for (int k=0;k<m;++k) for (int j=0;j<m;++j) for (int i=0;i<m;++i) {
        uint32_t idx = uint32_t((k*m+j)*m+i);
        if (k>0)   { M.col.push_back(idx-m*m); M.val.push_back(-1.0); }
        if (j>0)   { M.col.push_back(idx-m);   M.val.push_back(-1.0); }
        if (i>0)   { M.col.push_back(idx-1);   M.val.push_back(-1.0); }
        M.col.push_back(idx);                  M.val.push_back(6.0);
        if (i+1<m) { M.col.push_back(idx+1);   M.val.push_back(-1.0); }
        if (j+1<m) { M.col.push_back(idx+m);   M.val.push_back(-1.0); }
        if (k+1<m) { M.col.push_back(idx+m*m); M.val.push_back(-1.0); }
        M.ptr.push_back(uint32_t(M.col.size()));
    }
    std::mt19937_64 rng(42); std::uniform_real_distribution<double> d(-1.0, 1.0);
    M.x.resize(n); M.rhs.resize(n);
    for (size_t i=0;i<n;++i) { M.x[i]=d(rng); M.rhs[i]=d(rng); }
    return M;
}

static MatData make_27pt(int m) {
    MatData M; M.name = "fem3d_27pt_" + std::to_string(m);
    size_t n = size_t(m)*m*m; M.n = n; M.ptr.push_back(0);
    for (int k=0;k<m;++k) for (int j=0;j<m;++j) for (int i=0;i<m;++i) {
        for (int dk=-1;dk<=1;++dk) if (k+dk>=0 && k+dk<m)
        for (int dj=-1;dj<=1;++dj) if (j+dj>=0 && j+dj<m)
        for (int di=-1;di<=1;++di) if (i+di>=0 && i+di<m) {
            M.col.push_back(uint32_t(((k+dk)*m+(j+dj))*m+(i+di)));
            M.val.push_back((di==0&&dj==0&&dk==0)?26.0:-1.0);
        }
        M.ptr.push_back(uint32_t(M.col.size()));
    }
    std::mt19937_64 rng(43); std::uniform_real_distribution<double> d(-1.0, 1.0);
    M.x.resize(n); M.rhs.resize(n);
    for (size_t i=0;i<n;++i) { M.x[i]=d(rng); M.rhs[i]=d(rng); }
    return M;
}

static MatData make_galerkin(size_t n, size_t w) {
    MatData M; M.name = "galerkin_" + std::to_string(n) + "x" + std::to_string(w);
    M.n = n; M.ptr.push_back(0);
    std::mt19937_64 rng(44); std::uniform_real_distribution<double> d(-1.0, 1.0);
    for (size_t r=0;r<n;++r) {
        size_t b = (r > w/2) ? r - w/2 : 0;
        if (b + w > n) b = n - w;
        for (size_t k=0;k<w;++k) { M.col.push_back(uint32_t(b+k)); M.val.push_back(d(rng)); }
        M.ptr.push_back(uint32_t(M.col.size()));
    }
    M.x.resize(n); M.rhs.resize(n);
    for (size_t i=0;i<n;++i) { M.x[i]=d(rng); M.rhs[i]=d(rng); }
    return M;
}

template <class F1, class F2, class F3, class F4>
static void interleaved(int inner, int rounds, F1 &&f1, F2 &&f2, F3 &&f3, F4 &&f4,
                        double &m1, double &m2, double &m3, double &m4) {
    for (int w=0; w<4; ++w) { f1(); f2(); f3(); f4(); }
    std::vector<double> t1(rounds), t2(rounds), t3(rounds), t4(rounds);
    auto run = [inner](auto &&fn) {
        auto a = std::chrono::steady_clock::now();
        for (int k=0;k<inner;++k) fn();
        auto b = std::chrono::steady_clock::now();
        return std::chrono::duration<double, std::micro>(b - a).count() / inner;
    };
    for (int r=0; r<rounds; ++r) {
        t1[r] = run(f1); t2[r] = run(f2); t3[r] = run(f3); t4[r] = run(f4);
    }
    std::sort(t1.begin(), t1.end()); std::sort(t2.begin(), t2.end());
    std::sort(t3.begin(), t3.end()); std::sort(t4.begin(), t4.end());
    m1 = t1[rounds/2]; m2 = t2[rounds/2]; m3 = t3[rounds/2]; m4 = t4[rounds/2];
}

int main() {
    std::vector<MatData> mats = {
        make_galerkin(2048, 24), make_7pt(48), make_27pt(32), make_galerkin(8192, 48)
    };
    int inners[] = { 100, 10, 10, 20 };
    const int rounds = 25;
    volatile double sink = 0.0;
    for (size_t i = 0; i < mats.size(); ++i) {
        const auto &M = mats[i];
        std::vector<ptrdiff_t> ptr_p(M.ptr.begin(), M.ptr.end()), col_p(M.col.begin(), M.col.end());
        amgcl::backend::crs<double> Ad(M.n, M.n, ptr_p, col_p, M.val);
        amgcl::backend::numa_vector<double> xd(M.x), rhsd(M.rhs), yd(M.n);
        std::vector<double> yv(M.n, 0.0);
        double t_up, t_opt, t_rb, t_ro, r_up, r_opt, r_rb, r_ro;
        interleaved(inners[i], rounds,
            [&]{ run_up_spmv_d(1.0, Ad, xd, 0.0, yd); sink += yd[0]; },
            [&]{ run_opt_spmv_d(1.0, Ad, xd, 0.0, yd); sink += yd[0]; },
            [&]{ amgcl_rattle_csr_spmv_base(M.n, M.n, M.val.size(), M.ptr.data(), M.ptr.size(), M.col.data(), M.col.size(), M.val.data(), M.val.size(), M.x.data(), M.x.size(), yv.data(), yv.size(), 1.0, 0.0); sink += yv[0]; },
            [&]{ amgcl_rattle_csr_spmv_opt(M.n, M.n, M.val.size(), M.ptr.data(), M.ptr.size(), M.col.data(), M.col.size(), M.val.data(), M.val.size(), M.x.data(), M.x.size(), yv.data(), yv.size(), 1.0, 0.0); sink += yv[0]; },
            t_up, t_opt, t_rb, t_ro);
        interleaved(inners[i], rounds,
            [&]{ run_up_res_d(rhsd, Ad, xd, yd); sink += yd[0]; },
            [&]{ run_opt_res_d(rhsd, Ad, xd, yd); sink += yd[0]; },
            [&]{ amgcl_rattle_csr_residual_base(M.n, M.n, M.val.size(), M.ptr.data(), M.ptr.size(), M.col.data(), M.col.size(), M.val.data(), M.val.size(), M.rhs.data(), M.rhs.size(), M.x.data(), M.x.size(), yv.data(), yv.size()); sink += yv[0]; },
            [&]{ amgcl_rattle_csr_residual_opt(M.n, M.n, M.val.size(), M.ptr.data(), M.ptr.size(), M.col.data(), M.col.size(), M.val.data(), M.val.size(), M.rhs.data(), M.rhs.size(), M.x.data(), M.x.size(), yv.data(), yv.size()); sink += yv[0]; },
            r_up, r_opt, r_rb, r_ro);
        std::vector<float> valf(M.val.begin(), M.val.end()), xfv(M.x.begin(), M.x.end());
        amgcl::backend::crs<float> Af(M.n, M.n, ptr_p, col_p, valf);
        amgcl::backend::numa_vector<float> xf(xfv), yf(M.n);
        double f_up, f_opt, f_d1, f_d2;
        interleaved(inners[i], rounds,
            [&]{ run_up_spmv_f(1.0f, Af, xf, 0.0f, yf); sink += yf[0]; },
            [&]{ run_opt_spmv_f(1.0f, Af, xf, 0.0f, yf); sink += yf[0]; },
            [&]{ run_up_spmv_f(1.0f, Af, xf, 0.0f, yf); sink += yf[0]; },
            [&]{ run_opt_spmv_f(1.0f, Af, xf, 0.0f, yf); sink += yf[0]; },
            f_up, f_opt, f_d1, f_d2);
        std::printf("%-18s spmv(f64): up=%7.2f opt=%7.2f (%.2fx) | rbase=%7.2f ropt=%7.2f (%.2fx)\n",
                    M.name.c_str(), t_up, t_opt, t_up/t_opt, t_rb, t_ro, t_up/t_ro);
        std::printf("%-18s res (f64): up=%7.2f opt=%7.2f (%.2fx) | rbase=%7.2f ropt=%7.2f (%.2fx)\n",
                    M.name.c_str(), r_up, r_opt, r_up/r_opt, r_rb, r_ro, r_up/r_ro);
        std::printf("%-18s spmv(f32): up=%7.2f opt=%7.2f (%.2fx)\n",
                    M.name.c_str(), f_up, f_opt, f_up/f_opt);
    }
    (void)sink;
    return 0;
}
EOF

for cfg in \
  "GCC_O3_1T|g++|-O3 -std=c++17 -DAMGCL_NO_BOOST|taskset -c 0" \
  "GCC_O3_OMP4|g++|-O3 -fopenmp -std=c++17 -DAMGCL_NO_BOOST|OMP_NUM_THREADS=4 OMP_PROC_BIND=close OMP_PLACES=cores taskset -c 0-3" \
  "GCC_NATIVE_1T|g++|-O3 -march=native -std=c++17 -DAMGCL_NO_BOOST|taskset -c 0" \
  "CLANG_O3_1T|clang++|-O3 -std=c++17 -DAMGCL_NO_BOOST|taskset -c 0" \
  "CLANG_NATIVE_1T|clang++|-O3 -march=native -std=c++17 -DAMGCL_NO_BOOST|taskset -c 0"
do
  IFS='|' read -r label cxx flags runner <<< "$cfg"
  if ! command -v "$cxx" >/dev/null 2>&1; then
    echo "SKIP $label ($cxx not installed)"
    continue
  fi
  echo "================ $label ($cxx $flags) ================"
  $cxx $flags -I"$BUILD_DIR/up"  -I"$REPO_ROOT" -c "$BUILD_DIR/arm_up.cpp"  -o "$BUILD_DIR/arm_up.o"
  $cxx $flags -I"$BUILD_DIR/opt" -I"$REPO_ROOT" -c "$BUILD_DIR/arm_opt.cpp" -o "$BUILD_DIR/arm_opt.o"
  $cxx $flags -I"$REPO_ROOT" -I"$RATTLE_OPT_DIR/include" \
      "$BUILD_DIR/driver.cpp" "$BUILD_DIR/arm_up.o" "$BUILD_DIR/arm_opt.o" \
      -L"$LIB_DIR" -Wl,-rpath,"$LIB_DIR" -lamgcl_rattle -o "$BUILD_DIR/bench_bin"
  eval "$runner \"$BUILD_DIR/bench_bin\""
done
