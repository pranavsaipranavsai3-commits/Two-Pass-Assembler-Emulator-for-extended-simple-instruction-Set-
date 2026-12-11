/*
 * emu.cpp - Emulator for SIMPLEX instruction set
 * Author: Student
 *
 * Usage:
 *   emu [-trace] <file.obj>
 *
 * -trace : print register state + instruction before each step
 *
 * Outputs:
 *   <base>.trace  - full execution trace (also to stdout if -trace)
 *
 * Compile:
 *   g++ emu.cpp -o emu
 *
 * Instruction encoding:
 *   bits  7..0  = opcode
 *   bits 31..8  = signed 24-bit operand (sign-extended to 32 bits)
 *
 * Opcodes:
 *   ldc   0    B=A; A=operand
 *   adc   1    A=A+operand
 *   ldl   2    B=A; A=mem[SP+operand]
 *   stl   3    mem[SP+operand]=A; A=B
 *   ldnl  4    A=mem[A+operand]
 *   stnl  5    mem[A+operand]=B
 *   add   6    A=B+A
 *   sub   7    A=B-A
 *   shl   8    A=B<<A
 *   shr   9    A=B>>A   (logical)
 *   adj  10    SP=SP+operand
 *   a2sp 11    SP=A; A=B
 *   sp2a 12    B=A; A=SP
 *   call 13    B=A; A=PC; PC=PC+operand
 *   return 14  PC=A; A=B
 *   brz  15    if A==0: PC=PC+operand
 *   brlz 16    if A<0:  PC=PC+operand
 *   br   17    PC=PC+operand
 *   HALT 18    stop
 */

#include <bits/stdc++.h>
using namespace std;

/* ------------------------------------------------------------------ */
/* Machine constants                                                    */
/* ------------------------------------------------------------------ */

static const int MEM_SIZE = 1 << 20;   /* 1M words                    */
static unsigned int mem[MEM_SIZE];

/* Registers */
static int PC = 0;
static int SP = 0;
static int A  = 0;
static int B  = 0;

/* ------------------------------------------------------------------ */
/* Instruction metadata                                                 */
/* ------------------------------------------------------------------ */

static const char* mnemonics[] = {
    "ldc","adc","ldl","stl","ldnl","stnl",
    "add","sub","shl","shr","adj","a2sp","sp2a",
    "call","return","brz","brlz","br","HALT"
};
static const int NUM_OPS = 19;

static bool has_operand[] = {
    true,  /* ldc   0  */
    true,  /* adc   1  */
    true,  /* ldl   2  */
    true,  /* stl   3  */
    true,  /* ldnl  4  */
    true,  /* stnl  5  */
    false, /* add   6  */
    false, /* sub   7  */
    false, /* shl   8  */
    false, /* shr   9  */
    true,  /* adj  10  */
    false, /* a2sp 11  */
    false, /* sp2a 12  */
    true,  /* call 13  */
    false, /* return14 */
    true,  /* brz  15  */
    true,  /* brlz 16  */
    true,  /* br   17  */
    false  /* HALT 18  */
};

/* ------------------------------------------------------------------ */
/* Helpers                                                              */
/* ------------------------------------------------------------------ */

/* Extract sign-extended 24-bit operand from instruction word */
static int get_operand(unsigned int word) {
    int v = (int)(word >> 8);
    if (v & 0x800000) v |= (int)0xFF000000;
    return v;
}

static int get_opcode(unsigned int word) {
    return (int)(word & 0xFF);
}

static const char* mnemonic_of(int op) {
    if (op >= 0 && op < NUM_OPS) return mnemonics[op];
    return "???";
}

/* Safe memory read */
static unsigned int mem_read(int addr, int& err) {
    if (addr < 0 || addr >= MEM_SIZE) {
        fprintf(stderr, "ERROR: Memory read out of bounds: address=0x%08X\n",
                (unsigned)addr);
        err = 1;
        return 0;
    }
    return mem[addr];
}

/* Safe memory write */
static void mem_write(int addr, unsigned int val, int& err) {
    if (addr < 0 || addr >= MEM_SIZE) {
        fprintf(stderr, "ERROR: Memory write out of bounds: address=0x%08X\n",
                (unsigned)addr);
        err = 1;
        return;
    }
    mem[addr] = val;
}

/* ------------------------------------------------------------------ */
/* Main                                                                 */
/* ------------------------------------------------------------------ */

int main(int argc, char* argv[]) {

    bool   traceMode = false;
    string fileName;

    for (int a = 1; a < argc; a++) {
        if (string(argv[a]) == "-trace")
            traceMode = true;
        else
            fileName = argv[a];
    }

    if (fileName.empty()) {
        fprintf(stderr, "Usage: emu [-trace] <file.obj>\n");
        return 1;
    }

    /* ---- Load object file --------------------------------------- */
    FILE* f = fopen(fileName.c_str(), "rb");
    if (!f) {
        fprintf(stderr, "Error: cannot open '%s'\n", fileName.c_str());
        return 1;
    }

    int nWords = 0;
    unsigned int word;
    while (fread(&word, 4, 1, f) == 1) {
        if (nWords >= MEM_SIZE) {
            fprintf(stderr, "Error: object file too large\n");
            fclose(f);
            return 1;
        }
        mem[nWords++] = word;
    }
    fclose(f);

    if (nWords == 0) {
        fprintf(stderr, "Error: object file is empty\n");
        return 1;
    }

    /* ---- Open trace output file --------------------------------- */
    string base = fileName;
    size_t dot = base.rfind('.');
    if (dot != string::npos) base = base.substr(0, dot);

    FILE* ft = fopen((base + ".trace").c_str(), "w");
    if (!ft)
        fprintf(stderr, "Warning: cannot create trace file '%s.trace'\n",
                base.c_str());

    /* Emit a line to both stdout (if -trace) and trace file */
    auto emit = [&](const char* line) {
        if (traceMode) printf("%s\n", line);
        if (ft)        fprintf(ft, "%s\n", line);
    };

    /* ---- Execute ----------------------------------------------- */
    int  err     = 0;
    bool halted  = false;
    long stepCnt = 0;

    char buf[512];

    for (;;) {

        /* PC bounds check */
        if (PC < 0 || PC >= MEM_SIZE) {
            snprintf(buf, sizeof(buf),
                     "ERROR: PC out of bounds: 0x%08X", (unsigned)PC);
            emit(buf);
            err = 1;
            break;
        }

        unsigned int instr = mem[PC];
        int op  = get_opcode(instr);
        int opr = get_operand(instr);

        /* Print state BEFORE execution */
        if (op >= 0 && op < NUM_OPS && has_operand[op]) {
            snprintf(buf, sizeof(buf),
                "PC: %08X  SP: %08X  A: %08X  B: %08X  %s %d",
                (unsigned)PC, (unsigned)SP,
                (unsigned)A,  (unsigned)B,
                mnemonic_of(op), opr);
        } else {
            snprintf(buf, sizeof(buf),
                "PC: %08X  SP: %08X  A: %08X  B: %08X  %s",
                (unsigned)PC, (unsigned)SP,
                (unsigned)A,  (unsigned)B,
                mnemonic_of(op));
        }
        emit(buf);

        /* Advance PC before execution (branches adjust it further) */
        PC++;
        stepCnt++;

        /* Detect infinite loops / runaway programs */
        if (stepCnt > 10000000L) {
            snprintf(buf, sizeof(buf),
                "ERROR: Exceeded 10,000,000 instructions – possible infinite loop");
            emit(buf);
            err = 1;
            break;
        }

        /* Execute */
        switch (op) {
        case 0: /* ldc */
            B = A;
            A = opr;
            break;
        case 1: /* adc */
            A = A + opr;
            break;
        case 2: /* ldl */
            B = A;
            A = (int)mem_read(SP + opr, err);
            break;
        case 3: /* stl */
            mem_write(SP + opr, (unsigned int)A, err);
            A = B;
            break;
        case 4: /* ldnl */
            A = (int)mem_read(A + opr, err);
            break;
        case 5: /* stnl */
            mem_write(A + opr, (unsigned int)B, err);
            break;
        case 6: /* add */
            A = B + A;
            break;
        case 7: /* sub */
            A = B - A;
            break;
        case 8: /* shl */
            A = (int)((unsigned int)B << (unsigned int)A);
            break;
        case 9: /* shr  (logical) */
            A = (int)((unsigned int)B >> (unsigned int)A);
            break;
        case 10: /* adj */
            SP = SP + opr;
            break;
        case 11: /* a2sp */
            SP = A;
            A  = B;
            break;
        case 12: /* sp2a */
            B = A;
            A = SP;
            break;
        case 13: /* call */
            /* PC already incremented; spec: B=A; A=PC; PC=PC+offset        */
            /* PC here is already the "next instruction" address             */
            B  = A;
            A  = PC;       /* save return address (= incremented PC)        */
            PC = PC + opr; /* branch: PC (incremented) + offset             */
            break;
        case 14: /* return */
            PC = A;
            A  = B;
            break;
        case 15: /* brz */
            if (A == 0) PC = PC + opr;
            break;
        case 16: /* brlz */
            if (A < 0)  PC = PC + opr;
            break;
        case 17: /* br */
            PC = PC + opr;
            break;
        case 18: /* HALT */
            halted = true;
            break;
        default:
            snprintf(buf, sizeof(buf),
                "ERROR: Unknown opcode %d at PC 0x%08X", op, (unsigned)(PC-1));
            emit(buf);
            err = 1;
            break;
        }

        if (err || halted) break;
    }

    /* ---- Final register dump ------------------------------------ */
    snprintf(buf, sizeof(buf),
        "\nFinal registers:\nPC: %08X  SP: %08X  A: %08X  B: %08X",
        (unsigned)PC, (unsigned)SP, (unsigned)A, (unsigned)B);
    emit(buf);

    snprintf(buf, sizeof(buf), "Instructions executed: %ld", stepCnt);
    emit(buf);

    if (halted)
        emit("Halted normally.");
    else if (err)
        emit("Stopped due to error.");

    /* ---- Memory dump -------------------------------------------- */
    emit("\nMemory dump:");

    /* Print loaded region in rows of 4 words */
    for (int addr = 0; addr < nWords; ) {
        int n = snprintf(buf, sizeof(buf), "%08X", (unsigned)addr);
        int rowEnd = addr + 4;
        if (rowEnd > nWords) rowEnd = nWords;
        for (int j = addr; j < rowEnd; j++)
            n += snprintf(buf + n, sizeof(buf) - n, "  %08X", mem[j]);
        emit(buf);
        addr = rowEnd;
    }

    if (ft) fclose(ft);
    return err ? 1 : 0;
}
