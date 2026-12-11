=====================================================================
Two-Pass Assembler & Emulator for the Extended SIMPLE Instruction Set
=====================================================================

A two-pass assembler (assembler.cpp) and an emulator (emu.cpp) written in C++ for the SIMPLEX instruction set (19 instructions plus the data and SET directives). A bubble sort program (bubblesort.asm) is included as a working example.

FILES
-----

  File  |  Purpose
  assembler.cpp  |  Two-pass assembler: .asm to .obj, .lst, .log
  emu.cpp  |  Emulator: loads a .obj and executes it
  bubblesort.asm  |  Example program: sorts 11 numbers in ascending order

REQUIREMENTS
------------

- g++ (or any C++ compiler) with C++11 support. Both sources use <bits/stdc++.h>, which GCC and Clang (with libstdc++) provide.

BUILD
-----

g++ -std=c++11 -o assembler assembler.cpp
g++ -std=c++11 -o emu emu.cpp

RUNNING THE BUBBLE SORT EXAMPLE
-------------------------------

./assembler bubblesort.asm
./emu -trace bubblesort.obj

(On Windows use assembler.exe / emu.exe and drop the ./.)

Step 1: Assemble:

./assembler bubblesort.asm prints Assembly complete. Output: bubblesort.obj / .lst / .log and writes:

  Output  |  Description
  bubblesort.obj  |  Binary machine code (32-bit words, little-endian)
  bubblesort.lst  |  Listing: address, machine word, source
  bubblesort.log  |  Warnings, or errors if assembly failed

The input file must end in .asm. If there are errors, they are printed to stderr and written to the log, no .obj content is produced, and the program exits with code 1.

Step 2: Emulate:

./emu [-trace] <file.obj>

- Without -trace, the emulator runs silently.
- With -trace, every executed instruction is printed along with the PC, SP, A and B registers.
- In both cases a full trace and a memory dump are written to bubblesort.trace.

Expected result:

The program loads the array at label array (11 words, initially 9 8 7 6 5 4 3 2 1 0 0) and sorts it. The run executes 2328 instructions and ends with Halted normally. The memory dump at the end of bubblesort.trace shows the array at addresses 0x4C to 0x56:

0000004C  00000000  00000000  00000001  00000002
00000050  00000003  00000004  00000005  00000006
00000054  00000007  00000008  00000009

The values are 0 0 1 2 3 4 5 6 7 8 9, so the array is now sorted in ascending order.

ASSEMBLY SYNTAX
---------------

- Format: [label:] mnemonic [operand] [; comment]
- Mnemonics are case-insensitive. Internally HALT and SET are uppercase and all others lowercase.
- Operands can be decimal, hex (0x1000) or octal (leading 0), or a label name.
- Labels must start with a letter and contain only letters, digits or underscores.
- Branch and call instructions (call, brz, brlz, br, ldl, stl, ldnl, stnl) use offsets. For call, brz, brlz and br, labels are converted to a PC-relative offset automatically.

INSTRUCTION SET
---------------

  Opcode  |  Mnemonic  |  Operand  |  Operation
  0  |  ldc  |  value  |  B = A; A = value
  1  |  adc  |  value  |  A = A + value
  2  |  ldl  |  offset  |  B = A; A = mem[SP + offset]
  3  |  stl  |  offset  |  mem[SP + offset] = A; A = B
  4  |  ldnl  |  offset  |  A = mem[A + offset]
  5  |  stnl  |  offset  |  mem[A + offset] = B
  6  |  add  |  none  |  A = B + A
  7  |  sub  |  none  |  A = B - A
  8  |  shl  |  none  |  A = B << A
  9  |  shr  |  none  |  A = B >> A (logical)
  10  |  adj  |  value  |  SP = SP + value
  11  |  a2sp  |  none  |  SP = A; A = B
  12  |  sp2a  |  none  |  B = A; A = SP
  13  |  call  |  offset  |  B = A; A = PC; PC = PC + offset
  14  |  return  |  none  |  PC = A; A = B
  15  |  brz  |  offset  |  if A == 0: PC = PC + offset
  16  |  brlz  |  offset  |  if A < 0: PC = PC + offset
  17  |  br  |  offset  |  PC = PC + offset
  18  |  HALT  |  none  |  Stop the emulator

Directives:

- data <value> reserves one memory word holding the value.
- SET <value> sets the value of the label on that line. If the label was already declared by data, it is expanded into a 10-instruction runtime store sequence.

MACHINE ENCODING
----------------

Each instruction is one 32-bit word:

- bits 7..0: opcode
- bits 31..8: signed 24-bit operand (sign-extended by the emulator)

data words are stored as raw 32-bit values.

ERROR AND WARNING CHECKS (ASSEMBLER)
------------------------------------

Errors: bogus label name, duplicate label, bogus mnemonic, missing operand, unexpected operand, extra operand on a line, operand that is not a number or valid label, and use of an undefined label.

Warnings: label declared but never used, and no HALT found.

EMULATOR SAFETY CHECKS
----------------------

- Memory is 1M words (1 << 20). Out-of-bounds reads, writes or PC values stop execution with an error.
- Execution stops with an error after 10,000,000 instructions, to catch infinite loops.
- Unknown opcodes stop execution with an error.

LIMITATIONS
-----------

- Each program must be a single .asm file (no linking).
- The .obj format runs only on the included emulator.
- Assembler output file names are derived from the text before the first . in the path, so avoid dots in directory or file names.

AUTHOR
------

Name   : Pranav Sai Pudari
Roll No: 2401CS42
Institute: IIT Patna (2028 batch)
Course : Computer Architecture
