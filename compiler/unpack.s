# What a program made with `o5s build --bare --pack` starts with: it puts the real program
# where that was linked to and jumps into it. pack.o5s has the same as bytes, since not every
# C compiler takes this text the same way; tests/pack.o5s compares the two, and prints the
# bytes after a change here.
#
# The packed bytes are the output of an arithmetic coder. Before each bit some contexts, such as
# "the last two bytes", say what they know of it: each one has a place in a table for what came
# before, with a number that is the more above 0 the more likely a 0 is, and one for how wrong
# the guesses there were so far. The sum of the first numbers is the logarithm of the odds.
# What is wrong with the guess then changes all of these numbers, and the less the more was
# wrong before. What is written lies between two fixed addresses, whatever the input is: no
# byte of it is ever used as an address or a length.
#
# All of it works with whole numbers and with single steps on numbers with 53 bits, which
# IEEE 754 defines to the last bit, so every processor gets the same.
#
# edi  the byte that is being made: a 1 and then its bits so far
# edx  the range of the coder, ebp where in it the input is, esi the next bit of the input
# ecx  the contexts that are left
# bl   which bytes a context looks at: the highest bit is the last byte of the output, the
#      next one the byte before that
.intel_syntax noprefix
.text

# The file begins with this. What Linux does not look at in the two headers is code or numbers:
# they lie in each other, so that the one for what is loaded begins at the entry of the other.
# The program is entered at its second byte, where "ELF" are prefixes that change nothing.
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
.equ even, . - 2                # 127 * 2^23, the bits of 1.0f, as a float with the zeros in front
    .short 0x4E7E
.equ speed, . - 2               # a float, too: how fast it learns
    .short SPEED
.equ control, .                 # numbers with 53 bits, and no exceptions
    .short 0x27F
    .short 56, COUNT, PAGES, 0, 0  # one header, or two; and how much of the file, 64 KB and more
    .short COUNT, PAGES, 0, 0
# Here is the second one, if there are two: 8 bytes, and 8 with its kind and its rights.
.equ step, . - 2                # a float, too: how fast the factors learn, if there are any
    .short STEP
contexts:
    .fill CONTEXTS, 1, 0x80
start:
    pop   r10
    shl   esi, MORE
    syscall                     # all other registers are 0 when a program starts
here:
# From here to the numbers above.
.equ to_control, control - here
.equ to_even, even - here
.equ to_speed, speed - here
.equ to_step, step - here
.equ to_contexts, contexts - here - 1
    fldcw [rcx+to_control]
    xchg  r8, rcx
    push  rdi
    cdq
    inc   edx
    mov   dil, FIRST            # or mov di, FIRST

more:                           # the input begins at the bit that esi is now
    bt    [rip+input-SPAN/8], esi
    adc   ebp, ebp
    inc   esi
    add   edx, edx
each_bit:
    test  edx, edx
    jns   more

    fld   dword ptr [r8+to_even]
    fldz                        # this instead for a large program
    mov   cl, CONTEXTS
context:
    mov   bl, [r8+rcx+to_contexts]
    mov   eax, ecx              # each context has places of its own
    push  rdi
hash:
    xor   ah, [rdi]
    imul  eax, eax, HASH
next:
    dec   edi
    add   bl, bl
    jc    hash
    jnz   next
    pop   rdi
    shr   eax, SHIFT
    lea   eax, [rax*8+TABLE]
    push  rax
    fadd  dword ptr [rax]
    loop  context

# Only in large programs: the sum is made larger or smaller by what the last byte says, and the bits
# so far of this one.
factor:
    movzx eax, byte ptr [rdi-1]
    lea   ebx, [rax*4+FACTORS]
    movzx eax, byte ptr [rdi]
    lea   ecx, [rax*4+FACTORS+0x400]
    fld   dword ptr [rbx]
    fadd  dword ptr [rcx]
    fmul  st, st(1)
    fadd  st, st(1)
    fadd  dword ptr [r8+to_even]

    push  rdx
    fild  qword ptr [rsp]
    fxch
    fistp dword ptr [rsp]       # the bits of a float are nearly its logarithm, so read as a
    fld1                        # float these are the odds of a 0
    fadd  dword ptr [rsp]
    fdivp
    fistp qword ptr [rsp]       # what part of the range is for a 1
    pop   rax
    sub   edx, eax
    sub   ebp, eax
    jnc   1f
    add   ebp, eax              # it is a 1; this carries again
    xchg  eax, edx
    not   eax                   # which this leaves as it is, even when nothing is left for a 0
1:  rcr   eax, 1                # how wrong the guess was: below 0 for a 1
    or    al, 1                 # only in large programs, where it can be 0: that is no number to divide by
    push  rax
    fild  dword ptr [rsp]
    pop   rax
    fmul  dword ptr [r8+to_speed]
# Only in large programs: both factors learn from the sum and from how wrong it was.
    fmul  st(1), st
    fxch
    fmul  dword ptr [r8+to_step]
    fld   st
    fadd  dword ptr [rbx]
    fstp  dword ptr [rbx]
    fadd  dword ptr [rcx]
    fstp  dword ptr [rcx]
    xor   ecx, ecx

    mov   cl, CONTEXTS
learn:
    pop   rbx
    fld   st
    fabs
    fadd  dword ptr [rbx+4]
    fst   dword ptr [rbx+4]
    fsqrt
    fdivr st, st(1)
    fadd  dword ptr [rbx]
    fstp  dword ptr [rbx]
    loop  learn
    fstp  st
    add   eax, eax
    rcl   byte ptr [rdi], 1     # the 1 in front falls out after eight bits
again:
    jnc   each_bit
    scasb                       # edi + 1

# Calls have the target itself in the packed program, which is the same each time.
calls:
    cmp   byte ptr [rdi-5], 0xE8
    jne   1f
    sub   [rdi-4], edi
1:
# Or these and what is addressed from the place of the instruction.
places:
    mov   eax, [rdi-6]
    cmp   ah, 0xE8
    je    2f
    and   ax, 0xC745
    cmp   ax, 0x0501
    jne   3f
2:  sub   [rdi-4], edi
3:
# Once for each further part of the program: where the one before ends, and where it begins.
part:
    cmp   edi, ENDS
    jne   1f
    mov   edi, BEGINS
1:

end:
    cmp   di, END - BASE        # or cmp edi, END if the program is larger than 64 KB
    jae   leave
    inc   byte ptr [rdi]        # the 1 in front of the next byte; the first one comes from the input
    cmc
    jmp   again

leave:
    fninit
    mov   edi, TABLE            # munmap: the room to work, and esi is more than that
    push  11
    pop   rax
    syscall

    pop   rdi                   # BASE

# Once for each part that nobody may write to: mprotect.
protect:
    mov   edi, PART             # if that is not BASE
    push  RIGHTS
    pop   rdx
    mov   esi, edx              # for one page
    mov   esi, SIZE             # for more
    mov   al, 10
    syscall

    jmp   rbp                   # the input ends with the entry of the program; if it is damaged, this leads to nowhere
input:
