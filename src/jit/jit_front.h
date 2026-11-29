/* jit_front.h -- SPIKE (turmeric docs/reported/jit-godot-embedding-spike.md).
 *
 * The in-process replacement for `std::system("tur build --shared")` +
 * dlopen: Turmeric source -> C (the compiler's front half, tur_front) -> an
 * in-memory MIR image (libturi's tur_jit_compile_image).  No subprocess, no C
 * compiler, no artifact on disk.
 *
 * This is a measuring instrument, not a design.  It is compiled only under
 * `scons jit=yes` and reached only with TURMERIC_GODOT_JIT=1; nothing in the
 * default build links it. */
#ifndef TURMERIC_GODOT_JIT_FRONT_H
#define TURMERIC_GODOT_JIT_FRONT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct TgJitStats {
    double front_ms;   /* compile_to_c: read, elaborate, passes, emit       */
    double post_ms;    /* include hoist, autolink scan, split-preamble swap */
    double engine_ms;  /* c2mir + MIR_link + eager gen + __tur_static_init  */
    size_t c_bytes;    /* emitted C, before the split-preamble swap         */
    size_t c_lines;
    size_t jit_bytes;  /* what c2mir was actually handed                    */
    size_t jit_lines;
    int    split_used; /* the S2 split preamble engaged                     */
    long   rss_before_kb;
    long   rss_after_kb;
} TgJitStats;

/* Compile the module set reachable from `root_file` into one resident image.
 *
 *   root_file  a .tur whose (defmodule ...) imports the script module
 *   inc_dir    where those imports resolve (the staged src/ dir)
 *   sdk_root   a turmeric checkout or SDK root: <sdk_root>/stdlib is what
 *              compiled-mode elaboration preloads, <sdk_root>/src{,/runtime}
 *              is where the emitted C's `#include "hamt.h"` resolves
 *
 * Returns 0 and sets *out_image / *out_manifest (malloc'd, caller frees) on
 * success.  On failure returns nonzero and writes one line to err; the
 * compiler's own diagnostics have already gone to stderr. */
int tg_jit_build(const char *root_file, const char *inc_dir,
                 const char *sdk_root,
                 void **out_image, char **out_manifest,
                 TgJitStats *stats, char *err, size_t err_cap);

/* Address of the generated function `mangled`, or NULL. */
void *tg_jit_sym(void *image, const char *mangled);

/* Tear the image down.  Every pointer tg_jit_sym returned is dead after. */
void tg_jit_free(void *image);

/* 1 when this build of libturi carries the engine. */
int tg_jit_available(void);

#ifdef __cplusplus
}
#endif

#endif
