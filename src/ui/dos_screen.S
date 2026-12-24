/* GNU as, DJGPP cdecl, 386 integer instructions only.
   Each entry saves EBP/EBX/ESI/EDI as needed and all entry flags (including
   direction). DS/ES/FS/GS are untouched except ES in the video writer.
   Stack arguments are never changed. No routine calls back into C. */
.text
.code32
.globl _ep_dos_compare
/* Find the first unequal run, then convert it to PC text words.
   The 386 compares fastest with its string instructions: no loop in our code.
   ESI source, EDI previous then output, EBX first then attribute table,
   EDX end then column, ECX cells left then end, EAX scratch/result; EBP frame. */
_ep_dos_compare:
    pushl %ebp
    movl %esp,%ebp
    pushfl
    pushl %ebx
    pushl %esi
    pushl %edi
    movl 8(%ebp),%esi
    movl 12(%ebp),%edi
    movl 20(%ebp),%edx
    xorl %ebx,%ebx
    testl %edx,%edx         /* An empty row has nothing unequal. */
    jz 8f
    cld
    movl %edx,%ecx
    repe cmpsl              /* Run past equal cells; ECX counts down. */
    je 8f                   /* The whole row was equal. */
    movl %edx,%ebx
    subl %ecx,%ebx
    decl %ebx               /* CMPS stops one cell beyond the unequal one. */
    jecxz 11f               /* It was the last cell, so the run ends the row. */
    repne cmpsl             /* Run on to the next equal cell, if there is one. */
    jne 11f
    subl %ecx,%edx
    decl %edx
11: movl 8(%ebp),%esi       /* CMPS moved the source pointer: start again. */
3:  movl %edx,%eax            /* Save packed [first,end) as return value. */
    shll $16,%eax
    orl %ebx,%eax
    pushl %eax
    movl %edx,%ecx
    movl %ebx,%edx
    movl 24(%ebp),%ebx
    movl 16(%ebp),%edi
4:  movl (%esi,%edx,4),%eax  /* Fetch attribute first; AH holds its PC byte. */
    shrl $16,%eax
    movzbl (%ebx,%eax),%eax
    shll $8,%eax
    movb (%esi,%edx,4),%al   /* The common case needs only the original byte. */
    testl $0x10000,(%esi,%edx,4)
    jz 5f
    testl $0xff80,(%esi,%edx,4)
    jnz 5f
    pushl %ebx             /* ACS is uncommon: borrow table/index registers. */
    pushl %edx
    movzbl %al,%ebx
    movl 28(%ebp),%edx
    movb (%edx,%ebx,4),%al
    popl %edx
    popl %ebx
5:  movw %ax,(%edi,%edx,2)
    incl %edx
    cmpl %ecx,%edx
    jb 4b
    popl %eax
    jmp 9f
8:  xorl %eax,%eax
9:  popl %edi
    popl %esi
    popl %ebx
    popfl
    popl %ebp
    ret

.globl _ep_dos_write
/* Copy count PC text words from DS:ESI to the supplied selector:EDI.
   ECX count; EAX selector; EBP frame. REP MOVSL avoids a BIOS call for
   each cell and never reads slow video RAM. Preserve ES and entry DF. */
_ep_dos_write:
    pushl %ebp
    movl %esp,%ebp
    pushfl
    pushl %esi
    pushl %edi
    push %es
    movl 8(%ebp),%esi
    movl 12(%ebp),%edi
    movl 16(%ebp),%ecx
    movl 20(%ebp),%eax
    movw %ax,%es
    cld
    shrl $1,%ecx            /* Two cells at a time, then the odd one. */
    rep movsl
    jnc 1f                  /* MOVS leaves the carry from SHR alone. */
    movsw
1:
    pop %es
    popl %edi
    popl %esi
    popfl
    popl %ebp
    ret

.globl _ep_dos_same
/* Whether count 32-bit words at ESI and EDI are all equal: EAX 1 or 0. */
_ep_dos_same:
    pushl %ebp
    movl %esp,%ebp
    pushfl
    pushl %esi
    pushl %edi
    movl 8(%ebp),%esi
    movl 12(%ebp),%edi
    movl 16(%ebp),%ecx
    movl $1,%eax
    jecxz 1f                /* Nothing to compare counts as equal. */
    cld
    repe cmpsl
    je 1f
    xorl %eax,%eax
1:  popl %edi
    popl %esi
    popfl
    popl %ebp
    ret

.globl _ep_dos_ascii
/* Convert a printable ASCII prefix of 32-bit wchar_t/char32_t to cells.
   ESI text, EDI cells, ECX limit, EDX attributes, EAX length, EBX glyph.
   Stop before controls, NUL or Unicode; the caller handles that character. */
_ep_dos_ascii:
    pushl %ebp
    movl %esp,%ebp
    pushfl
    pushl %ebx
    pushl %esi
    pushl %edi
    movl 8(%ebp),%esi
    movl 12(%ebp),%edi
    movl 16(%ebp),%ecx
    movl 20(%ebp),%edx
    xorl %eax,%eax
    cmpl $2,24(%ebp)        /* Select width once, outside the character loop. */
    je 3f
1:  cmpl %ecx,%eax
    jae 2f
    movl (%esi,%eax,4),%ebx
    subl $32,%ebx           /* Unsigned range test also rejects NUL. */
    cmpl $94,%ebx
    ja 2f
    addl $32,%ebx
    orl %edx,%ebx
    movl %ebx,(%edi,%eax,4)
    incl %eax
    jmp 1b
3:  cmpl %ecx,%eax          /* DJGPP wchar_t uses the 16-bit input loop. */
    jae 2f
    movzwl (%esi,%eax,2),%ebx
    subl $32,%ebx
    cmpl $94,%ebx
    ja 2f
    addl $32,%ebx
    orl %edx,%ebx
    movl %ebx,(%edi,%eax,4)
    incl %eax
    jmp 3b
2:  popl %edi
    popl %esi
    popl %ebx
    popfl
    popl %ebp
    ret
