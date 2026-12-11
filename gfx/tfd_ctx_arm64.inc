/* tfd_ctx_arm64.inc - bionic has no getcontext/makecontext/swapcontext. Minimal aarch64 replacement used by the
 * green-thread scheduler in tfd_runtime.c. Only active for Android arm64; everything else keeps <ucontext.h>. */
#if defined(__ANDROID__) && defined(__aarch64__)
#include <stdint.h>
#include <stddef.h>
#include <string.h>
typedef struct {
    uint64_t x[12];                                   /* x19..x30 (x[10]=x29, x[11]=x30/lr) */
    uint64_t sp;
    uint64_t d[8];                                    /* d8..d15 */
    struct { void *ss_sp; size_t ss_size; } uc_stack; /* same field names the runtime already sets */
    void *uc_link;
} tfd_ctx_t;
void tfd_ctx_swap(tfd_ctx_t *from, tfd_ctx_t *to);
__asm__(
    ".text\n.balign 16\n.global tfd_ctx_swap\n.type tfd_ctx_swap,%function\ntfd_ctx_swap:\n"
    "stp x19, x20, [x0, #0]\nstp x21, x22, [x0, #16]\nstp x23, x24, [x0, #32]\n"
    "stp x25, x26, [x0, #48]\nstp x27, x28, [x0, #64]\nstp x29, x30, [x0, #80]\n"
    "mov x9, sp\nstr x9, [x0, #96]\n"
    "stp d8, d9, [x0, #104]\nstp d10, d11, [x0, #120]\nstp d12, d13, [x0, #136]\nstp d14, d15, [x0, #152]\n"
    "ldp x19, x20, [x1, #0]\nldp x21, x22, [x1, #16]\nldp x23, x24, [x1, #32]\n"
    "ldp x25, x26, [x1, #48]\nldp x27, x28, [x1, #64]\nldp x29, x30, [x1, #80]\n"
    "ldr x9, [x1, #96]\nmov sp, x9\n"
    "ldp d8, d9, [x1, #104]\nldp d10, d11, [x1, #120]\nldp d12, d13, [x1, #136]\nldp d14, d15, [x1, #152]\n"
    "ret\n.size tfd_ctx_swap, .-tfd_ctx_swap\n");
static inline int tfd_getcontext(tfd_ctx_t *c) { memset(c, 0, sizeof *c); return 0; }
static inline void tfd_makecontext(tfd_ctx_t *c, void (*fn)(void)) {
    uintptr_t top = ((uintptr_t)c->uc_stack.ss_sp + c->uc_stack.ss_size) & ~(uintptr_t)15;
    memset(c->x, 0, sizeof c->x); memset(c->d, 0, sizeof c->d);
    c->x[11] = (uint64_t)(uintptr_t)fn;               /* x30: `ret` in tfd_ctx_swap enters fn */
    c->sp = top;
}
#define ucontext_t tfd_ctx_t
#define getcontext(c) tfd_getcontext(c)
#define makecontext(c, fn, argc) tfd_makecontext((c), (void (*)(void))(fn))
#define swapcontext(a, b) (tfd_ctx_swap((a), (b)), 0)
#endif
