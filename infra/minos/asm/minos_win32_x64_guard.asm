.code

EXTERN minos_auto_memory_get_info : PROC

EXTERN minos_auto_memory_set_access_violation_cont_helper : PROC

EXTERN ReleaseSRWLockExclusive : PROC



?mem_set_access_violation_cont@minos@@YAPEAXPEAX_KPEAW4AccessViolationContHandle@1@@Z PROC FRAME

	; The definition of `minos::automem_set_access_violation_cont`.
	; Its entrypoint must be written in assembly, since we need to know its
	; return address so we can later restore it. Indirecting through another
	; function and only doing the tiniest bit of work in assembly does not
	; work, since the outer function's stack would be trampled upon the second
	; return.
	;
	; Arguments:
	;   rcx - void* begin
	;   rdx - u64 size
	;   r8  - minos::AccessViolationContinuationHandle* out      
	;
	; Return:
	;   rax - nullptr (Access violation address on subsequent returns)



	; Allocate 32 bytes for shadow space for calls, plus 8 bytes to align the
	; stack to 16 bytes as required by the win32 x64 calling convention.
	sub rsp, 40
	.allocstack 40
	.endprolog



	; Load pointer to g_auto_memory via `minos_auto_memory_get_info`.
	call minos_auto_memory_get_info

	; This is the fourth argument to
	; `minos_auto_memory_set_access_violation_cont_helper`, so it goes into
	; `r9` ...
	mov r9, rax

	; ... We also store it in our shadow space so we can access it later when
	; we need the address of the SRWLOCK at its start to release it.
	mov [rsp + 48], rax



	; Call helper that handles non-asm-needing modifications to
	; `AutoMemoryGuardContext` and returns it in `rax`.

	call minos_auto_memory_set_access_violation_cont_helper



	; Put all nonvolatile registers into the `AutoMemoryGuardContext` at `rax`
	; offset by 128 to allow for smaller instruction encodings in subsequent
	; `mov`s, since address offsets are signed, and now all fit into 8 bits.
	add rax, 128

	; Load our return address from the stack. We'll return there from an
	; exception handler when an access violation in the guarded auto-memory
	; occurs.

	mov rdx, [rsp + 40]
	mov [rax - 128], rdx

	; We need to restore rsp + 48 to reflect the caller's stack just before the
	; call instead of our own rsp, which has our own return address (8 bytes)
	; and 40 bytes of callee shadow space pushed on top of that.

	lea rdx, [rsp + 48]

	mov [rax - 120], rbx;
	mov [rax - 112], rbp;
	mov [rax - 104], rdi;
	mov [rax -  96], rsi;
	mov [rax -  88], rdx;    ; Adjusted rsp, see above.
	mov [rax -  80], r12;
	mov [rax -  72], r13;
	mov [rax -  64], r14;
	mov [rax -  56], r15;

	movaps [rax -  48], xmm6
	movaps [rax -  32], xmm7
	movaps [rax -  16], xmm8
	movaps [rax      ], xmm9
	movaps [rax +  16], xmm10
	movaps [rax +  32], xmm11
	movaps [rax +  48], xmm12
	movaps [rax +  64], xmm13
	movaps [rax +  80], xmm14
	movaps [rax +  96], xmm15

	stmxcsr [rax + 112]

	; The SRWLOCK we need to unlock sits right at the start of
	; `g_minos_win32_x64_auto_memory_ptr`, so we can just re-load that from our
	; shadow space as the argument to `ReleaseSRWLockExclusive`.
	mov rcx, [rsp + 48]

	; Call `ReleaseSRWLockExclusive` to unlock the global auto-memory lock.
	; This is done after setting the restore context to avoid racing with a
	; parallel `minos::automem_remove_access_violation_cont` +
	; `minos::automem_set_access_violation_cont` call.
	call ReleaseSRWLockExclusive

	; Put a nullptr (0) into the return value register `rax` to indicate the
	; initial return.
	xor eax, eax

	; Restore stack, then return.

	add rsp, 40

	ret

?mem_set_access_violation_cont@minos@@YAPEAXPEAX_KPEAW4AccessViolationContHandle@1@@Z ENDP

END
