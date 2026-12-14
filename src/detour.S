// Signature-agnostic AArch64 detours. Each shim saves every argument register
// (x0-x8, q0-q7) plus LR, calls the C++ capture hook with x0/x1 still holding
// (JNIEnv*, jobject), restores the frame and branches to the trampoline.
    .text

    .macro MAKE_DETOUR sym, orig
    .globl  \sym
    .hidden \sym
    .type   \sym, %function
\sym:
    sub     sp, sp, #0xe0
    stp     x0, x1, [sp, #0]
    stp     x2, x3, [sp, #16]
    stp     x4, x5, [sp, #32]
    stp     x6, x7, [sp, #48]
    stp     x8, x30, [sp, #64]
    stp     q0, q1, [sp, #80]
    stp     q2, q3, [sp, #112]
    stp     q4, q5, [sp, #144]
    stp     q6, q7, [sp, #176]
    bl      toast_capture
    ldp     x0, x1, [sp, #0]
    ldp     x2, x3, [sp, #16]
    ldp     x4, x5, [sp, #32]
    ldp     x6, x7, [sp, #48]
    ldp     x8, x30, [sp, #64]
    ldp     q0, q1, [sp, #80]
    ldp     q2, q3, [sp, #112]
    ldp     q4, q5, [sp, #144]
    ldp     q6, q7, [sp, #176]
    add     sp, sp, #0xe0
    adrp    x16, \orig
    ldr     x16, [x16, #:lo12:\orig]
    br      x16
    .size   \sym, . - \sym
    .endm

    .hidden toast_original_resize
    .hidden toast_original_setup
    MAKE_DETOUR toast_detour_resize, toast_original_resize
    MAKE_DETOUR toast_detour_setup,  toast_original_setup
