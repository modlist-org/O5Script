# What a program made with `o5s build --bare --pack` starts with: it puts the real program
# where that was linked to and jumps into it. pack.o5s has the same as bytes, since not every
# C compiler takes this text the same way; tests/pack.o5s compares the two, and prints the
# bytes after a change here.
#
# The packed bytes are the output of an arithmetic coder. Before each bit eight contexts,
# such as "the last two bytes", say how often a 0 and a 1 came after the same before. The
# logarithms of these odds are added up with weights that learn from each bit. What is
# written lies between two fixed addresses, whatever the input is: no byte of it is ever
# used as an address or a length.
#
# All of it works with whole numbers and with single steps on `float` that IEEE 754 defines
# to the last bit, so every processor gets the same.
#
# edi  the byte that is being made: a 1 and then its bits so far
# ebp  the range of the coder, r13d where in it the input is, r9d the next bit of the input
# ebx  the contexts that are left, one byte for each: its highest bit is the last byte of
#      the output, the next one the byte before that; later how wrong the guess was
# r10d the sum, r8 the stack as it was
.intel_syntax noprefix
.text

# The file begins with this. What Linux does not look at in the two headers is code: they lie
# in each other, so that the one for what is loaded begins at the entry of the other. The
# program is entered at its second byte, where "ELF" are prefixes that change nothing.
file:
    .byte 0x7F, 0x45, 0x4C, 0x46
    mov   edi, BASE             # mmap: all of the program and room to work
    push  3                     # to read and write
    pop   rdx
    push  9
    pop   rax
    .byte 0xBE                  # mov esi, 0x3E0002: how much
    .short 2, 62                # a program with fixed addresses, for x86-64
    push  0x32                  # private, no file, here and nowhere else
    .byte 0xEB, start - 1f      # jmp start
1:  .long 1, 5                  # is loaded, to be read and executed; and the entry, 0x500000001
    .quad 24                    # from where in the file; and where these headers begin
    .quad 0x500000018           # to where
    .byte 0, 0, 0, 0, 0, 0
    .short 56, COUNT, PAGES, 0, 0  # one header, or two; and how much of the file, 64 KB and more
    .short COUNT, PAGES, 0, 0
    # Here is the second one, if there are two: 8 bytes, and 8 with its kind and its rights.
start:
    pop   r10
    shl   esi, MORE             # only if 4 MB are not enough
    syscall                     # all other registers are 0 when a program starts
    mov   r8, rsp
    inc   ebp
    mov   di, FIRST

    mov   eax, 0x3E800000       # 0.25f, twice
    movd  xmm6, eax
    unpcklps xmm6, xmm6
each_byte:
    inc   byte ptr [rdi]
each_bit:
    movabs rbx, 0x80004050A0C08820
    xor   r10d, r10d
context:
    movzx eax, bl               # two weights: by the last byte and by the one before
    mov   ah, [rdi-1]
    lea   esi, [rax*4+WEIGHTS]
    mov   ah, [rdi-2]
    lea   ecx, [rax*4+WEIGHTS+0x40000]
    push  rsi
    push  rcx
    mov   eax, ebx
    push  rdi
hash:
    xor   al, [rdi]
    imul  eax, eax, 0x9E3779B1
next:
    dec   edi
    add   bl, bl
    jc    hash
    jnz   next
    pop   rdi
    shr   eax, SHIFT
    lea   eax, [rax*2+TABLE]    # how many zeros there were, and how many ones
    push  rax
    movd  xmm0, [rax]
    punpcklbw xmm0, xmm7
    punpcklwd xmm0, xmm7
    cvtdq2ps xmm0, xmm0
    addps xmm0, xmm6
    pshufd xmm1, xmm0, 1        # the bits of a float are nearly its logarithm
    psubd xmm0, xmm1
    movd  eax, xmm0
    push  rax
    mov   esi, [rsi]
    add   esi, [rcx]
    add   esi, 0x09000000       # what a weight is at first
    imul  esi
    add   r10d, edx
    shr   rbx, 8
    jnz   context

    lea   eax, [r10*8+0x3E800000]  # and back: the odds of a 0, times 0.25
    movd  xmm0, eax
    addss xmm0, xmm6
    mov   eax, 0x4E7FFF80       # a bit less than 2^30
    movd  xmm1, eax
    divss xmm1, xmm0
    cvttss2si rax, xmm1         # the chance of a 1, times 2^32
    or    al, 2                 # never none at all
fill:
    test  ebp, ebp
    js    full
    bt    [rip+input], r9d
    adc   r13d, r13d
    inc   r9d
    add   ebp, ebp
    jmp   fill
full:
    mov   ebx, eax
    mul   ebp
    sub   ebp, edx
    sub   r13d, edx
    jnc   known
    add   r13d, edx             # it is a 1; this carries again
    mov   ebp, edx
known:
    sbb   r11d, r11d            # from here on the carry is the bit
    rcr   ebx, 1
learn:
    pop   rax
    imul  ebx
    pop   rax
    pop   rcx
    pop   rsi
    add   [rsi], edx
    add   [rcx], edx
    sub   eax, r11d
    inc   byte ptr [rax]        # one more of these, at most 255
    jnz   1f
    dec   byte ptr [rax]
1:  xor   al, 1                 # and of the others about half, if there were more than two
    mov   cl, [rax]
    shr   cl, 1
    jz    2f
    adc   cl, 1
    mov   [rax], cl
2:  cmp   rsp, r8
    jne   learn
    add   ebx, ebx
    rcl   byte ptr [rdi], 1     # the 1 in front falls out after eight bits
    jnc   each_bit
    inc   edi

# Once for each further part of the program: where the one before ends, and where it begins.
part:
    cmp   edi, ENDS
    jne   1f
    mov   edi, BEGINS
1:

    cmp   edi, END
    jb    each_byte

# Once for each part with code. Calls, and what is addressed from the place of the
# instruction, have the target itself in the packed program, which is the same each time.
code:
    mov   edi, CODE
1:  mov   eax, [rdi]
    and   eax, 0xC700B8
    cmp   eax, 0x050008
    je    2f
    cmp   byte ptr [rdi+2], 0xE8
    jne   3f
2:  sub   [rdi+3], edi
    add   edi, 4
3:  inc   edi
    cmp   edi, CODE_END
    jb    1b

# Once for each part that nobody may write to.
protect:
    mov   edi, PART             # mprotect
    mov   esi, SIZE
    push  RIGHTS
    pop   rdx
    push  10
    pop   rax
    syscall

leave:
    mov   edi, TABLE            # munmap: the room to work
    mov   esi, ROOM
    push  11
    pop   rax
    syscall
# What is left of the input is known. If it is damaged, this leads to nowhere.
    lea   eax, [r13+ENTRY]
    jmp   rax
input:
