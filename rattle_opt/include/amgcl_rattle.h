#ifndef AMGCL_RATTLE_H
#define AMGCL_RATTLE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Verified x86-64 Rattle CSR SpMV & residual kernels (`libamgcl_rattle.so`).
 *
 * Preconditions (matching `dsp_core::valid_csr` in the Rattle contracts):
 *   - All pointers are non-NULL when the corresponding slice length is > 0.
 *   - Output slices (`y`, `res`) do not alias any input slice.
 *   - `ptr_len == nrows + 1`
 *   - `col_len == nnz` and `val_len == nnz`
 *   - `x_len >= ncols`, `y_len >= nrows` (and `rhs_len >= nrows`, `res_len >= nrows`)
 *   - For all `0 <= r < nrows`: `ptr[r] <= ptr[r + 1] <= nnz`
 *   - For all `0 <= p < nnz`:   `col[p] < ncols`
 */

void amgcl_rattle_csr_spmv_base(
    size_t nrows,
    size_t ncols,
    size_t nnz,
    const uint32_t *ptr_ptr, size_t ptr_len,
    const uint32_t *col_ptr, size_t col_len,
    const double *val_ptr, size_t val_len,
    const double *x_ptr, size_t x_len,
    double *y_ptr, size_t y_len,
    double alpha,
    double beta
);

void amgcl_rattle_csr_residual_base(
    size_t nrows,
    size_t ncols,
    size_t nnz,
    const uint32_t *ptr_ptr, size_t ptr_len,
    const uint32_t *col_ptr, size_t col_len,
    const double *val_ptr, size_t val_len,
    const double *rhs_ptr, size_t rhs_len,
    const double *x_ptr, size_t x_len,
    double *res_ptr, size_t res_len
);

void amgcl_rattle_csr_spmv_opt(
    size_t nrows,
    size_t ncols,
    size_t nnz,
    const uint32_t *ptr_ptr, size_t ptr_len,
    const uint32_t *col_ptr, size_t col_len,
    const double *val_ptr, size_t val_len,
    const double *x_ptr, size_t x_len,
    double *y_ptr, size_t y_len,
    double alpha,
    double beta
);

void amgcl_rattle_csr_residual_opt(
    size_t nrows,
    size_t ncols,
    size_t nnz,
    const uint32_t *ptr_ptr, size_t ptr_len,
    const uint32_t *col_ptr, size_t col_len,
    const double *val_ptr, size_t val_len,
    const double *rhs_ptr, size_t rhs_len,
    const double *x_ptr, size_t x_len,
    double *res_ptr, size_t res_len
);

#ifdef __cplusplus
}
#endif

#endif /* AMGCL_RATTLE_H */
