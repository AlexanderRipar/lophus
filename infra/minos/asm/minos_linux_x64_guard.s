	.intel_syntax noprefix
	.text
	.global _ZN5minos29mem_set_access_violation_contEPvmPNS_25AccessViolationContHandleE
	.type _ZN5minos29mem_set_access_violation_contEPvmPNS_25AccessViolationContHandleE, @function

_ZN5minos29mem_set_access_violation_contEPvmPNS_25AccessViolationContHandleE:

	# ARG REGS
	# rdi
	# rsi
	# rdx
	# rcx
	# r8
	# r9
	#
	# VOL REGS
	# rax (ret lo)
	# rdi (arg 1, ret hi)
	# rsi (arg 2)
	# rdx (arg 3)
	# rcx (arg 4)
	# r8  (arg 5)
	# r9  (arg 6)
	# r10
	# r11
	#
	# NON-VOL REGS
	# rbx
	# rsp (stack pointer)
	# rbp (frame pointer)
	# r12
	# r13
	# r14
	# r15

	# Arguments:
	#   rdi - void* begin
	#   rsi - u64 size
	#   rdx - minos::AccessViolationContinuationHandle* out
	#
	# Return:
	#   rax - nullptr (Access violation address on subsequent returns)

	# Save arguments before call.
	push rdi
	push rsi
	push rdx

	# Call helper for inserting the new region into g_auto_memory, acquiring
	# its mutex and updating `*out` . This takes the same arguments as us, so
	# we just forward them. The return value (`rax`) is the address of the
	# `AutoMemoryGuardContext` we are supposed to write the current processor
	# state to.
	call minos_auto_memory_set_access_violation_cont_pre_helper

	# Restore arguments.
	pop rdx
	pop rsi
	pop rdi

	# Load return address into `rcx`.
	mov rcx, [rsp]

	# Load caller's `rsp` (i.e., `rsp` with the return address popped off) into
	# `r8`.
	lea r8, [rsp + 8]

	# Store nonvolatile registers in `AutoMemoryGuardContext*` returned by
	# `minos_auto_memory_set_access_violation_cont_pre_helper`.

	mov [rax],      rcx # Return address.
	mov [rax +  8], rbx
	mov [rax + 16], r8  # Caller's `rsp`.
	mov [rax + 24], rbp
	mov [rax + 32], r12
	mov [rax + 40], r13
	mov [rax + 48], r14
	mov [rax + 56], r15

	# Call helper to release the g_auto_memory mutex. This takes no arguments
	# and returns nothing.
	call minos_auto_memory_set_access_violation_cont_post_helper

	# Set return value register `rax` to zero.
	xor eax, eax

	ret



# This magical incantation is apparently necessary to avoid having an
# executable stack, idk.
.section .note.GNU-stack, "", @progbits
