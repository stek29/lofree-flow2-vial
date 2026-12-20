// SPDX-License-Identifier: GPL-2.0-or-later
/* ARMv7-M instructions as the Cortex-M3 has them: each is decoded once, then run from the decoded form.
   Checked against Unicorn by tools/boot/check_cpu.py. */
#include "core.h"

/* ---- operations ------------------------------------------------------------------------------------------- */
/* Data processing: each with an immediate (I), a register (R) and a shifted register (X) as second operand, without and
   with (S) setting the flags. */
#define LOGIC(X) X(AND, a & b) X(BIC, a & ~b) X(ORR, a | b) X(ORN, a | ~b) X(EOR, a ^ b) X(MOV, b) X(MVN, ~b)
#define SUMS(X) X(ADD, a, b, 0) X(ADC, a, b, cf) X(SUB, a, ~b, 1) X(SBC, a, ~b, cf) X(RSB, ~a, b, 1)
#define LOGIC_TESTS(X) X(TST, a & b) X(TEQ, a ^ b)
#define SUM_TESTS(X) X(CMP, a, ~b, 1) X(CMN, a, b, 0)

#define FORMS(X, name) X(name##_I) X(name##_R) X(name##_X)
#define BOTH(X, name) FORMS(X, name) FORMS(X, name##S)
#define OPS(X) \
    X(NEW) X(HOOK) X(UNDEFINED) X(NOP) X(IT) X(SVC) X(BKPT) X(WFI) X(CPS) X(MRS) X(MSR) X(CLREX) \
    BOTH(X, AND) BOTH(X, BIC) BOTH(X, ORR) BOTH(X, ORN) BOTH(X, EOR) BOTH(X, MOV) BOTH(X, MVN) \
    BOTH(X, ADD) BOTH(X, ADC) BOTH(X, SUB) BOTH(X, SBC) BOTH(X, RSB) \
    FORMS(X, TST) FORMS(X, TEQ) FORMS(X, CMP) FORMS(X, CMN) \
    X(SHIFT) X(ADD_HIGH) X(MOV_HIGH) X(CMP_HIGH) X(ADR) X(MOVT) \
    X(B) X(BCC) X(BL) X(BX) X(BLX) X(CBZ) X(CBNZ) X(TBB) X(TBH) \
    X(LDR_I) X(LDRH_I) X(LDRB_I) X(LDRSH_I) X(LDRSB_I) X(STR_I) X(STRH_I) X(STRB_I) \
    X(LDR_R) X(LDRH_R) X(LDRB_R) X(LDRSH_R) X(LDRSB_R) X(STR_R) X(STRH_R) X(STRB_R) \
    X(LDR_L) \
    X(LOAD) X(STORE) /* any other form: writeback, literal, into the PC */ \
    X(LDM) X(STM) X(LDRD) X(STRD) X(LDREX) X(STREX) \
    X(SXTH) X(SXTB) X(UXTH) X(UXTB) X(REV) X(REV16) X(REVSH) X(RBIT) X(CLZ) \
    X(MUL) X(MLA) X(MLS) X(SMULL) X(UMULL) X(SMLAL) X(UMLAL) X(SDIV) X(UDIV) \
    X(SBFX) X(UBFX) X(BFI) X(SSAT) X(USAT)
#define X(name) OP_##name,
enum { OPS(X) OP_COUNT };
#undef X
_Static_assert(OP_COUNT < 256, "op is one byte");

enum { S_NEVER, S_OUTSIDE_IT, S_ALWAYS };
enum { LSL, LSR, ASR, ROR, RRX };

/* ---- decoding --------------------------------------------------------------------------------------------- */
static int32_t sign(uint32_t v, int width) { return (int32_t)(v << (32 - width)) >> (32 - width); }

/* One of SIX, or of THREE for the tests. `base` is its _I form. */
static void operation(Insn *d, int base, int form, int s, int rd, int rn) {
    bool test = base >= OP_TST_I && base <= OP_CMN_X;
    d->op = (uint8_t)(base + form + (s && !test ? 3 : 0));
    d->s = (uint8_t)s;
    d->rd = (uint8_t)rd;
    d->rn = (uint8_t)rn;
}

/* Second operand: a register with a shift by a fixed amount. */
static int shifted(Insn *d, uint32_t type, uint32_t amount, uint32_t rm) {
    d->rm = (uint8_t)rm;
    if (type == LSL && !amount)
        return 1;
    if (!amount && type == ROR)
        type = RRX;
    d->shift = (uint8_t)type;
    d->imm = amount ? amount : type == RRX ? 1 : 32;
    return 2;
}

/* The 12-bit constants of Thumb-2. x: the carry comes from bit 31. */
static uint32_t expand(uint32_t v, uint8_t *x) {
    uint32_t b = v & 0xFF;
    *x = 0;
    if (v >> 10) {
        uint32_t value = b | 0x80, n = v >> 7;
        *x = 1;
        return value >> n | value << (32 - n);
    }
    switch (v >> 8) {
    case 0: return b;
    case 1: return b | b << 16;
    case 2: return b << 8 | b << 24;
    default: return b * 0x01010101u;
    }
}

static void memory(Insn *d, bool load, uint32_t size, bool is_signed, bool by_register) {
    static const uint8_t loads[2][3] = {{OP_LDRB_I, OP_LDRH_I, OP_LDR_I}, {OP_LDRSB_I, OP_LDRSH_I, OP_LDR_I}};
    static const uint8_t stores[3] = {OP_STRB_I, OP_STRH_I, OP_STR_I};
    int op = load ? loads[is_signed][size] : stores[size];
    d->op = (uint8_t)(op + (by_register ? OP_LDR_R - OP_LDR_I : 0));
}

static void decode16(Insn *d, uint32_t h) {
    static const uint8_t alu[16] = {OP_AND_I, OP_EOR_I, 0, 0, 0, OP_ADC_I, OP_SBC_I, 0, OP_TST_I, 0, OP_CMP_I, OP_CMN_I,
                                    OP_ORR_I, 0, OP_BIC_I, OP_MVN_I};
    uint32_t a = h & 7, b = h >> 3 & 7, e = h >> 6 & 7, t = h >> 8 & 7, i8 = h & 0xFF, i5 = h >> 6 & 31;
    d->len = 2;
    switch (h >> 11) {
    case 0: case 1: case 2:
        operation(d, OP_MOV_I, shifted(d, h >> 11, i5, b), S_OUTSIDE_IT, (int)a, 0);
        return;
    case 3:
        operation(d, h & 0x200 ? OP_SUB_I : OP_ADD_I, h & 0x400 ? 0 : 1, S_OUTSIDE_IT, (int)a, (int)b);
        d->rm = (uint8_t)e;
        d->imm = e;
        return;
    case 4: operation(d, OP_MOV_I, 0, S_OUTSIDE_IT, (int)t, 0); d->imm = i8; return;
    case 5: operation(d, OP_CMP_I, 0, S_ALWAYS, 0, (int)t); d->imm = i8; return;
    case 6: operation(d, OP_ADD_I, 0, S_OUTSIDE_IT, (int)t, (int)t); d->imm = i8; return;
    case 7: operation(d, OP_SUB_I, 0, S_OUTSIDE_IT, (int)t, (int)t); d->imm = i8; return;
    case 8:
        if (h & 0x400) {
            d->rm = h >> 3 & 15;
            d->rd = d->rn = (uint8_t)(a | (h >> 4 & 8));
            switch (h >> 8 & 3) {
            case 0:
                if (d->rd == 15 || d->rd == 13 || d->rm == 15) d->op = OP_ADD_HIGH;
                else operation(d, OP_ADD_I, 1, S_NEVER, d->rd, d->rd);
                return;
            case 1:
                if (d->rn == 15 || d->rm == 15) d->op = OP_CMP_HIGH;
                else operation(d, OP_CMP_I, 1, S_ALWAYS, 0, d->rn);
                return;
            case 2:
                if (d->rd == 15 || d->rd == 13 || d->rm == 15) d->op = OP_MOV_HIGH;
                else operation(d, OP_MOV_I, 1, S_NEVER, d->rd, 0);
                return;
            default: d->op = h & 0x80 ? OP_BLX : OP_BX; return;
            }
        }
        d->rm = (uint8_t)b;
        switch (h >> 6 & 15) {
        case 2: case 3: case 4: case 7:
            d->op = OP_SHIFT;
            d->shift = (h >> 6 & 15) == 7 ? ROR : (uint8_t)((h >> 6 & 15) - 2);
            d->s = S_OUTSIDE_IT;
            d->rd = d->rn = (uint8_t)a;
            return;
        case 9: operation(d, OP_RSB_I, 0, S_OUTSIDE_IT, (int)a, (int)b); d->imm = 0; return;
        case 13: d->op = OP_MUL; d->rd = d->rn = (uint8_t)a; d->s = S_OUTSIDE_IT; return;
        default: operation(d, alu[h >> 6 & 15], 1, S_OUTSIDE_IT, (int)a, (int)a); return;
        }
    case 9: d->op = OP_LDR_L; d->rd = (uint8_t)t; d->imm = i8 << 2; return;
    case 10: case 11: {
        static const uint8_t ops[8] = {OP_STR_R, OP_STRH_R, OP_STRB_R, OP_LDRSB_R, OP_LDR_R, OP_LDRH_R, OP_LDRB_R, OP_LDRSH_R};
        d->op = ops[h >> 9 & 7];
        d->rd = (uint8_t)a; d->rn = (uint8_t)b; d->rm = (uint8_t)e;
        return;
    }
    case 12: case 13: d->op = h & 0x800 ? OP_LDR_I : OP_STR_I; d->imm = i5 << 2; d->rd = (uint8_t)a; d->rn = (uint8_t)b; return;
    case 14: case 15: d->op = h & 0x800 ? OP_LDRB_I : OP_STRB_I; d->imm = i5; d->rd = (uint8_t)a; d->rn = (uint8_t)b; return;
    case 16: case 17: d->op = h & 0x800 ? OP_LDRH_I : OP_STRH_I; d->imm = i5 << 1; d->rd = (uint8_t)a; d->rn = (uint8_t)b; return;
    case 18: case 19: d->op = h & 0x800 ? OP_LDR_I : OP_STR_I; d->imm = i8 << 2; d->rd = (uint8_t)t; d->rn = 13; return;
    case 20: d->op = OP_ADR; d->rd = (uint8_t)t; d->imm = i8 << 2; return;
    case 21: operation(d, OP_ADD_I, 0, S_NEVER, (int)t, 13); d->imm = i8 << 2; return;
    case 22: case 23:
        if ((h & 0xFF00) == 0xB000) {
            operation(d, h & 0x80 ? OP_SUB_I : OP_ADD_I, 0, S_NEVER, 13, 13);
            d->imm = (h & 0x7F) << 2;
        } else if ((h & 0xF500) == 0xB100) {
            d->op = h & 0x800 ? OP_CBNZ : OP_CBZ;
            d->rn = (uint8_t)a;
            d->imm = (h >> 9 & 1) << 6 | (h >> 3 & 31) << 1;
        } else if ((h & 0xFF00) == 0xB200) {
            static const uint8_t ops[4] = {OP_SXTH, OP_SXTB, OP_UXTH, OP_UXTB};
            d->op = ops[h >> 6 & 3];
            d->rd = (uint8_t)a; d->rm = (uint8_t)b;
        } else if ((h & 0xFE00) == 0xB400 || (h & 0xFE00) == 0xBC00) {
            bool pop = h & 0x800;
            d->op = pop ? OP_LDM : OP_STM;
            d->rn = 13;
            d->x = 1;                                   /* writeback */
            d->s = !pop;                                /* downwards */
            d->imm = i8 | (h >> 8 & 1) << (pop ? 15 : 14);
        } else if ((h & 0xFFE8) == 0xB660) {
            d->op = OP_CPS;
            d->x = h >> 4 & 1;                          /* 1: mask */
            d->imm = h & 3;                             /* bit 0 FAULTMASK, bit 1 PRIMASK */
        } else if ((h & 0xFF00) == 0xBA00 && (h >> 6 & 3) != 2) {
            static const uint8_t ops[4] = {OP_REV, OP_REV16, 0, OP_REVSH};
            d->op = ops[h >> 6 & 3];
            d->rd = (uint8_t)a; d->rm = (uint8_t)b;
        } else if ((h & 0xFF00) == 0xBE00) {
            d->op = OP_BKPT;
        } else if ((h & 0xFF00) == 0xBF00) {
            d->op = h & 15 ? OP_IT : h == 0xBF30 ? OP_WFI : OP_NOP;
            d->imm = i8;
        } else {
            d->op = OP_UNDEFINED;
        }
        return;
    case 24: case 25:
        d->op = h & 0x800 ? OP_LDM : OP_STM;
        d->rn = (uint8_t)t;
        d->imm = i8;
        d->x = !(h & 0x800) || !(i8 >> t & 1);
        return;
    case 26: case 27: {
        uint32_t cond = h >> 8 & 15;
        if (cond == 14) d->op = OP_UNDEFINED;
        else if (cond == 15) d->op = OP_SVC;
        else { d->op = OP_BCC; d->x = (uint8_t)cond; d->imm = (uint32_t)sign(i8, 8) * 2 + 4; }
        return;
    }
    case 28: d->op = OP_B; d->imm = (uint32_t)sign(h & 0x7FF, 11) * 2 + 4; return;
    default: d->op = OP_UNDEFINED; return;
    }
}

static const uint8_t DP[16] = {OP_AND_I, OP_BIC_I, OP_ORR_I, OP_ORN_I, OP_EOR_I, 0, 0, 0, OP_ADD_I, 0, OP_ADC_I, OP_SBC_I, 0,
                               OP_SUB_I, OP_RSB_I, 0};

static void data_processing(Insn *d, uint32_t op, bool s, int form, int rd, int rn) {
    int base = DP[op];
    if (rd == 15 && s && (op == 0 || op == 4 || op == 8 || op == 13))
        base = op == 0 ? OP_TST_I : op == 4 ? OP_TEQ_I : op == 8 ? OP_CMN_I : OP_CMP_I;
    else if (rn == 15 && (op == 2 || op == 3))
        base = op == 2 ? OP_MOV_I : OP_MVN_I;
    if (!base) { d->op = OP_UNDEFINED; return; }
    operation(d, base, form, s ? S_ALWAYS : S_NEVER, rd, rn == 15 ? 0 : rn);
}

static void decode32(Insn *d, uint32_t h, uint32_t l) {
    uint32_t rn = h & 15, rt = l >> 12, rd = l >> 8 & 15, rm = l & 15, i8 = l & 0xFF;
    uint32_t imm12 = (h >> 10 & 1) << 11 | (l >> 12 & 7) << 8 | i8;
    d->len = 4;
    d->op = OP_UNDEFINED;
    d->rd = (uint8_t)rd; d->rn = (uint8_t)rn; d->rm = (uint8_t)rm;
    if ((h & 0xFE40) == 0xE800) {                       /* several registers */
        uint32_t kind = h >> 7 & 3;
        if (kind != 1 && kind != 2) return;
        d->op = h & 0x10 ? OP_LDM : OP_STM;
        d->x = h >> 5 & 1;
        d->s = kind == 2;
        d->imm = l;
        if (d->op == OP_LDM && l >> rn & 1) d->x = 0;
    } else if ((h & 0xFE40) == 0xE840) {                /* two registers, exclusive, table branch */
        bool p = h & 0x100, u = h & 0x80, w = h & 0x20, load = h & 0x10;
        if (p || w) {
            d->op = load ? OP_LDRD : OP_STRD;
            d->rd = (uint8_t)rt; d->rm = (uint8_t)rd;
            d->imm = u ? i8 << 2 : 0u - (i8 << 2);
            d->x = (uint8_t)(p | w << 1);
        } else if (!u) {
            d->op = load ? OP_LDREX : OP_STREX;         /* STREX: value in rm, result in rd */
            d->rm = (uint8_t)rt;
            if (load) d->rd = (uint8_t)rt;
            d->imm = i8 << 2;
            d->x = 2;
        } else {
            uint32_t kind = l >> 4 & 15;
            if (kind < 2 && load) d->op = kind ? OP_TBH : OP_TBB;
            else if (kind == 4 || kind == 5) {
                d->op = load ? OP_LDREX : OP_STREX;
                d->rd = (uint8_t)(load ? rt : rm); d->rm = (uint8_t)rt;
                d->x = kind & 1;
            }
        }
    } else if ((h & 0xFE00) == 0xEA00) {                /* shifted register */
        int form = shifted(d, l >> 4 & 3, (l >> 12 & 7) << 2 | (l >> 6 & 3), rm);
        data_processing(d, h >> 5 & 15, h >> 4 & 1, form, (int)rd, (int)rn);
    } else if ((h & 0xFA00) == 0xF000 && !(l & 0x8000)) {       /* 12-bit constant */
        d->imm = expand(imm12, &d->x);
        data_processing(d, h >> 5 & 15, h >> 4 & 1, 0, (int)rd, (int)rn);
    } else if ((h & 0xFA00) == 0xF200 && !(l & 0x8000)) {       /* plain constant */
        uint32_t lsb = (l >> 12 & 7) << 2 | (l >> 6 & 3), width = l & 31;
        switch (h >> 4 & 31) {
        case 0: case 10:
            if (rn == 15) { d->op = OP_ADR; d->imm = h & 0xA0 ? 0u - imm12 : imm12; return; }
            operation(d, h & 0xA0 ? OP_SUB_I : OP_ADD_I, 0, S_NEVER, (int)rd, (int)rn);
            d->imm = imm12;
            return;
        case 4: operation(d, OP_MOV_I, 0, S_NEVER, (int)rd, 0); d->imm = rn << 12 | imm12; return;
        case 12: d->op = OP_MOVT; d->imm = rn << 12 | imm12; return;
        case 16: case 18: case 24: case 26:
            if (h & 0x20 && !lsb) return;               /* SSAT16 and USAT16: not on this core */
            d->op = h & 0x80 ? OP_USAT : OP_SSAT;
            d->shift = h & 0x20 ? ASR : LSL;
            d->imm = lsb;
            d->x = (uint8_t)(h & 0x80 ? width : width + 1);
            return;
        case 20: case 28:
            if (lsb + width > 31) return;
            d->op = h & 0x80 ? OP_UBFX : OP_SBFX;
            d->imm = lsb; d->x = (uint8_t)(width + 1);
            return;
        case 22:
            if (width < lsb) return;
            d->op = OP_BFI;                             /* rn 15: BFC */
            d->imm = lsb; d->x = (uint8_t)(width - lsb + 1);
            return;
        default: return;
        }
    } else if ((h & 0xF800) == 0xF000) {                /* branches and system */
        uint32_t s = h >> 10 & 1, j1 = l >> 13 & 1, j2 = l >> 11 & 1;
        if (l & 0x1000) {
            uint32_t v = s << 24 | (~(j1 ^ s) & 1) << 23 | (~(j2 ^ s) & 1) << 22 | (h & 0x3FF) << 12 | (l & 0x7FF) << 1;
            d->op = l & 0x4000 ? OP_BL : OP_B;
            d->imm = (uint32_t)sign(v, 25) + 4;
        } else if (l & 0x4000) {
            return;                                     /* BLX to ARM code */
        } else if ((h >> 7 & 7) != 7) {
            d->op = OP_BCC;
            d->x = h >> 6 & 15;
            d->imm = (uint32_t)sign(s << 20 | j2 << 19 | j1 << 18 | (h & 0x3F) << 12 | (l & 0x7FF) << 1, 21) + 4;
        } else if ((h & 0xFFE0) == 0xF380) {
            d->op = OP_MSR; d->imm = i8; d->x = l >> 10 & 3;
        } else if ((h & 0xFFE0) == 0xF3E0) {
            d->op = OP_MRS; d->imm = i8;
        } else if (h == 0xF3AF) {
            d->op = i8 == 3 ? OP_WFI : OP_NOP;
        } else if (h == 0xF3BF) {
            uint32_t kind = l >> 4 & 15;
            d->op = kind == 2 ? OP_CLREX : kind >= 4 && kind <= 6 ? OP_NOP : OP_UNDEFINED;
        }
    } else if ((h & 0xFE00) == 0xF800) {                /* one register to or from memory */
        bool load = h & 0x10, is_signed = h & 0x100, direct = h & 0x80;
        uint32_t size = h >> 5 & 3;
        if (size == 3 || (is_signed && (!load || size == 2))) return;
        if (load && rt == 15 && size != 2) { d->op = OP_NOP; return; }     /* preload */
        d->rd = (uint8_t)rt;
        if (load && rn == 15) {
            d->op = OP_LOAD;
            d->imm = direct ? l & 0xFFF : 0u - (l & 0xFFF);
            d->shift = (uint8_t)(size | is_signed << 2);
            d->x = 1;
            return;
        }
        if (rn == 15) return;
        if (direct || !(l & 0x800)) {
            bool by_register = !direct;
            if (by_register && (l & 0xFC0)) return;
            if (load && rt == 15) {
                d->op = OP_LOAD;
                d->shift = 2;
                d->x = (uint8_t)(1 | by_register << 2);
                d->imm = by_register ? l >> 4 & 3 : l & 0xFFF;
                return;
            }
            memory(d, load, size, is_signed, by_register);
            d->imm = direct ? l & 0xFFF : l >> 4 & 3;
            return;
        }
        bool p = l & 0x400, u = l & 0x200, w = l & 0x100;
        if (!p && !w) return;
        d->op = load ? OP_LOAD : OP_STORE;
        d->shift = (uint8_t)(size | is_signed << 2);
        d->imm = u ? i8 : 0u - i8;
        d->x = (uint8_t)(p | (w && !(p && u && !w)) << 1);
        if (p && u && !w) d->x = 1;                     /* unprivileged form: the same here */
    } else if ((h & 0xFF00) == 0xFA00 && rt == 15) {    /* register operations */
        uint32_t a = h >> 4 & 15, b = l >> 4 & 15;
        if (a < 8 && !b) {
            d->op = OP_SHIFT;
            d->shift = (uint8_t)(a >> 1);
            d->s = a & 1 ? S_ALWAYS : S_NEVER;
        } else if (b >= 8 && b < 12 && rn == 15 && (a < 2 || a == 4 || a == 5)) {
            d->op = a == 0 ? OP_SXTH : a == 1 ? OP_UXTH : a == 4 ? OP_SXTB : OP_UXTB;
            d->imm = (b & 3) * 8;
        } else if (a == 9 && b >= 8 && b < 12) {
            static const uint8_t ops[4] = {OP_REV, OP_REV16, OP_RBIT, OP_REVSH};
            d->op = ops[b & 3];
        } else if (a == 11 && b == 8) {
            d->op = OP_CLZ;
        }
    } else if ((h & 0xFF80) == 0xFB00) {
        uint32_t kind = l >> 4 & 15;
        if (h >> 4 & 7 || kind > 1) return;
        d->op = kind ? OP_MLS : rt == 15 ? OP_MUL : OP_MLA;
        d->x = (uint8_t)rt;
    } else if ((h & 0xFF80) == 0xFB80) {
        uint32_t kind = l >> 4 & 15, what = h >> 4 & 7;
        static const uint8_t ops[8] = {OP_SMULL, OP_SDIV, OP_UMULL, OP_UDIV, OP_SMLAL, 0, OP_UMLAL, 0};
        if (!ops[what] || kind != (what == 1 || what == 3 ? 15 : 0)) return;
        d->op = ops[what];
        d->x = (uint8_t)rt;
    }
}

/* ---- status ------------------------------------------------------------------------------------------------ */
static bool psp_in_use(const Core *c) { return !c->f.nactive[0] && c->control & 2; }
void sp_out(Core *c) { *(psp_in_use(c) ? &c->psp : &c->msp) = c->r[13]; }
void sp_in(Core *c) { c->r[13] = psp_in_use(c) ? c->psp : c->msp; }

uint32_t xpsr_get(const Core *c) {
    return (c->nf & 0x80000000u) | (uint32_t)(c->zf == 0) << 30 | c->cf << 29 | c->vf << 28 | 1u << 24 | c->ipsr
           | (c->it & 3) << 25 | (c->it & 0xFC) << 8;
}

void xpsr_flags_set(Core *c, uint32_t v) {
    c->nf = v & 0x80000000u;
    c->zf = !(v >> 30 & 1);
    c->cf = v >> 29 & 1;
    c->vf = v >> 28 & 1;
}

static uint32_t mrs(Core *c, uint32_t which) {
    sp_out(c);
    if (which < 8)
        return (which & 4 ? 0 : xpsr_get(c) & 0xF8000000u) | (which & 1 ? c->ipsr : 0);
    switch (which) {
    case 8: return c->msp;
    case 9: return c->psp;
    case 16: return c->primask;
    case 17: case 18: return c->basepri;
    case 19: return c->faultmask;
    case 20: return c->control;
    default: return 0;
    }
}

static void msr(Core *c, uint32_t which, uint32_t mask, uint32_t v) {
    sp_out(c);
    if (which < 4) {
        if (mask & 2) xpsr_flags_set(c, v);
        return;
    }
    switch (which) {
    case 8: c->msp = v & ~3u; break;
    case 9: c->psp = v & ~3u; break;
    case 16: c->primask = v & 1; break;
    case 17: c->basepri = v & 0xF0; break;              /* 4 priority bits */
    case 18: if (v & 0xF0 && (!c->basepri || (v & 0xF0) < c->basepri)) c->basepri = v & 0xF0; break;
    case 19: c->faultmask = v & 1; break;
    case 20: c->control = F(nactive) ? (c->control & 2) | (v & 1) : v & 3; break;
    default: break;
    }
    sp_in(c);
}

/* ---- running ------------------------------------------------------------------------------------------------ */
static inline bool holds(uint32_t cond, uint32_t nf, uint32_t zf, uint32_t cf, uint32_t vf) {
    bool n = nf >> 31, z = !zf, yes;
    switch (cond >> 1) {
    case 0: yes = z; break;
    case 1: yes = cf; break;
    case 2: yes = n; break;
    case 3: yes = vf; break;
    case 4: yes = cf && !z; break;
    case 5: yes = n == (bool)vf; break;
    case 6: yes = n == (bool)vf && !z; break;
    default: return true;
    }
    return yes ^ (cond & 1);
}

/* The IT state for the instruction after this one. */
static inline uint32_t it_after(uint32_t it) { return it & 7 ? (it & 0xE0) | (it << 1 & 0x1F) : 0; }

static inline uint32_t shift_by(uint32_t v, uint32_t type, uint32_t n, uint32_t *carry) {
    if (!n) return v;
    switch (type) {
    case LSL:
        *carry = n <= 32 ? v >> (32 - n) & 1 : 0;
        return n < 32 ? v << n : 0;
    case LSR:
        *carry = n <= 32 ? v >> (n - 1) & 1 : 0;
        return n < 32 ? v >> n : 0;
    case ASR:
        if (n > 31) { *carry = v >> 31; return (uint32_t)((int32_t)v >> 31); }
        *carry = v >> (n - 1) & 1;
        return (uint32_t)((int32_t)v >> n);
    case ROR:
        n &= 31;
        if (n) v = v >> n | v << (32 - n);
        *carry = v >> 31;
        return v;
    default: {                                          /* RRX */
        uint32_t in = *carry;
        *carry = v & 1;
        return v >> 1 | in << 31;
    }
    }
}

static uint32_t reversed_bits(uint32_t v) {
    uint32_t out = 0;
    for (int i = 0; i < 32; i++) out |= (v >> i & 1) << (31 - i);
    return out;
}

static uint32_t saturated(int64_t v, int64_t low, int64_t high) { return (uint32_t)(v < low ? low : v > high ? high : v); }

static const char *MISALIGNED = "unaligned access to several registers, or an exclusive one";

/* Run `budget` instructions, or fewer when something needs core_run's attention. Time and c->f.pc are up to date on return. */
int cpu_execute(Core *c, int64_t budget) {
    uint32_t *const r = c->r;
    const double ns0 = F(ns), each = CYCLES_PER_INSTRUCTION * 1e9 / F(freq);
    int64_t left = budget;
    uint32_t pc = F(pc), nf = c->nf, zf = c->zf, cf = c->cf, vf = c->vf, it = c->it;
    Insn slow;

    c->post = POST_NONE;
    c->recheck = false;

/* Time as it is before the instruction that runs now, for everything outside the processor */
#define SYNC() (F(ns) = ns0 + (double)(budget - left) * each, F(pc) = pc)
/* End after this instruction, keeping the count right */
#define LAST() (budget -= left - 1, left = 1)
#define POST(what) (c->post = (what), LAST())
#define FAULT(text) do { c->fault_text = (text); goto fault; } while (0)

#define READ(address, size, out) do { \
        uint32_t a_ = (address), o_ = a_ - RAM; \
        if (o_ <= RAM_SIZE - (size)) { out = 0; memcpy(&(out), c->ram + o_, (size)); } \
        else { uint32_t v_; SYNC(); if (!slow_read(c, a_, (size), &v_)) goto fault; out = v_; if (c->recheck) LAST(); } \
    } while (0)
#define WRITE(address, size, value) do { \
        uint32_t a_ = (address), o_ = a_ - RAM, v_ = (value); \
        if (o_ <= RAM_SIZE - (size)) memcpy(c->ram + o_, &v_, (size)); \
        else { SYNC(); if (!slow_write(c, a_, (size), v_)) goto fault; if (c->recheck) LAST(); } \
    } while (0)
/* Put a value in the PC: a branch, or the return from an exception */
#define JUMP(value) do { \
        uint32_t to_ = (value); \
        if (to_ >= 0xF0000000u && F(nactive)) { c->post_value = to_; POST(POST_RETURN); next = to_; } \
        else if (!(to_ & 1)) FAULT("jump to ARM code"); \
        else next = to_ & ~1u; \
    } while (0)
#define FLAGS() (in->s == S_ALWAYS || !it)
#define SUM(x, y, carry) uint32_t x_ = (x), y_ = (y); uint64_t sum_ = (uint64_t)x_ + y_ + (carry); uint32_t v = (uint32_t)sum_
#define SUM_FLAGS() (nf = zf = v, cf = (uint32_t)(sum_ >> 32), vf = (~(x_ ^ y_) & (x_ ^ v)) >> 31)

#define X(name) [OP_##name] = &&do_##name,
    static const void *const plain[OP_COUNT] = {OPS(X)};
#undef X
#define X(name) [OP_##name] = &&in_it_block,
    static const void *const conditional[OP_COUNT] = {OPS(X)};
#undef X
    /* Where to go for the next instruction. Inside an IT block: first to in_it_block, which looks at the condition. `it`
       belongs to the instruction under way then, and `fresh` says that it was brought up to date already. */
    const void *const *table = it ? conditional : plain;
    bool fresh = true;
    const Insn *in;
    uint32_t next;

/* A real branch, so that the computer can guess it and doesn't have to wait for `len` to know the next address. */
#define KEEP_BRANCH() __asm__ volatile("")
/* Every operation ends with its own copy of this jump: the computer learns much better what follows what. */
#define START() do { \
        uint32_t offset_ = pc & ~FLASH; \
        if (__builtin_expect(offset_ >= FLASH_SIZE, 0)) goto outside; \
        in = &c->insns[offset_ >> 1]; \
        next = pc + 2; \
        if (in->len == 4) { KEEP_BRANCH(); next = pc + 4; } \
        goto *table[in->op]; \
    } while (0)
#define NEXT() do { pc = next; if (__builtin_expect(--left <= 0, 0)) goto done; START(); } while (0)
#define CASE(name) do_##name

    if (left <= 0) goto out;
    START();

    outside: {
        uint32_t h, l;
        if (pc - ROM < ROM_CODE) {
            if (table == conditional && !fresh) it = it_after(it);
            c->post = POST_ROM;
            goto out;
        }
        if (pc - RAM >= RAM_SIZE - 3) FAULT("Invalid memory fetch (UC_ERR_FETCH_UNMAPPED)");
        h = c->ram[pc - RAM] | c->ram[pc - RAM + 1] << 8;
        l = c->ram[pc - RAM + 2] | c->ram[pc - RAM + 3] << 8;
        memset(&slow, 0, sizeof slow);
        if (h >= 0xE800) decode32(&slow, h, l); else decode16(&slow, h);
        in = &slow;
        next = pc + in->len;
        goto *table[in->op];
    }
    in_it_block: {
        if (!fresh) {
            it = it_after(it);
            if (!it) { table = plain; fresh = true; goto *table[in->op]; }
        }
        fresh = in->op == OP_NEW || in->op == OP_HOOK;
        if (fresh || holds(it >> 4, nf, zf, cf, vf)) goto *plain[in->op];
        NEXT();
    }
    CASE(NEW): CASE(HOOK): {
        uint32_t h, l, offset = pc & ~FLASH;
        if (in->op == OP_HOOK && !c->hook_resume) { c->hook_pc = pc; c->post = POST_HOOK; goto out; }
        c->hook_resume = false;
        h = c->flash[offset] | c->flash[offset + 1] << 8;
        l = c->flash[offset + 2] | c->flash[offset + 3] << 8;           /* there are 4 spare bytes at the end */
        Insn *d = in->op == OP_HOOK ? &slow : &c->insns[offset >> 1];
        memset(d, 0, sizeof *d);
        if (h >= 0xE800) decode32(d, h, l); else decode16(d, h);
        in = d;
        next = pc + in->len;
        goto *table[in->op];
    }
    CASE(UNDEFINED): FAULT("Invalid instruction (UC_ERR_INSN_INVALID)");
    CASE(BKPT): FAULT("breakpoint");
    CASE(NOP): NEXT();
    CASE(IT):                                     /* takes no time: the chip runs it together with the next one */
        it = in->imm;
        table = conditional;
        fresh = true;
        pc = next;
        START();
    CASE(SVC): POST(POST_SVC); NEXT();
    CASE(WFI): POST(POST_WFI); NEXT();
    CASE(CLREX): c->exclusive = 0; NEXT();
    CASE(CPS):
        if (in->imm & 1) c->faultmask = in->x;
        if (in->imm & 2) c->primask = in->x;
        if (!in->x && ready(c)) LAST();
        NEXT();
    CASE(MRS):
        c->nf = nf; c->zf = zf; c->cf = cf; c->vf = vf; c->it = 0;
        r[in->rd] = mrs(c, in->imm);
        NEXT();
    CASE(MSR):
        msr(c, in->imm, in->x, r[in->rn]);
        if (in->imm < 4 && in->x & 2) { nf = c->nf; zf = c->zf; cf = c->cf; vf = c->vf; }
        if (in->imm >= 16 && ready(c)) LAST();
        NEXT();

#define OPERAND_I(...) { const uint32_t a = r[in->rn], b = in->imm; uint32_t carry = in->x ? b >> 31 : cf; (void)a; (void)carry; __VA_ARGS__ NEXT(); }
#define OPERAND_R(...) { const uint32_t a = r[in->rn], b = r[in->rm]; uint32_t carry = cf; (void)a; (void)carry; __VA_ARGS__ NEXT(); }
#define OPERAND_X(...) { uint32_t carry = cf; const uint32_t a = r[in->rn], b = shift_by(r[in->rm], in->shift, in->imm, &carry); (void)a; (void)carry; __VA_ARGS__ NEXT(); }
#define ALL(name, ...) \
    CASE(name##_I): OPERAND_I(__VA_ARGS__) CASE(name##_R): OPERAND_R(__VA_ARGS__) CASE(name##_X): OPERAND_X(__VA_ARGS__)
#define LOGIC_CASES(name, value) \
    ALL(name, r[in->rd] = (value);) \
    ALL(name##S, { uint32_t v = (value); r[in->rd] = v; if (FLAGS()) { nf = zf = v; cf = carry; } })
#define SUM_CASES(name, x, y, c_in) \
    ALL(name, r[in->rd] = (x) + (y) + (c_in);) \
    ALL(name##S, { SUM(x, y, c_in); r[in->rd] = v; if (FLAGS()) SUM_FLAGS(); })
#define LOGIC_TEST_CASES(name, value) ALL(name, { nf = zf = (value); cf = carry; })
#define SUM_TEST_CASES(name, x, y, c_in) ALL(name, { SUM(x, y, c_in); SUM_FLAGS(); })
    LOGIC(LOGIC_CASES)
    SUMS(SUM_CASES)
    LOGIC_TESTS(LOGIC_TEST_CASES)
    SUM_TESTS(SUM_TEST_CASES)

    CASE(SHIFT): {
        uint32_t carry = cf, v = shift_by(r[in->rn], in->shift, r[in->rm] & 0xFF, &carry);
        r[in->rd] = v;
        if (in->s && FLAGS()) { nf = zf = v; cf = carry; }
        NEXT();
    }
    CASE(ADD_HIGH): CASE(MOV_HIGH): {
        uint32_t b = in->rm == 15 ? pc + 4 : r[in->rm], v;
        v = in->op == OP_MOV_HIGH ? b : (in->rd == 15 ? pc + 4 : r[in->rd]) + b;
        if (in->rd == 15) next = v & ~1u;
        else r[in->rd] = in->rd == 13 ? v & ~3u : v;
        NEXT();
    }
    CASE(CMP_HIGH): {
        SUM(in->rn == 15 ? pc + 4 : r[in->rn], ~(in->rm == 15 ? pc + 4 : r[in->rm]), 1);
        SUM_FLAGS();
        NEXT();
    }
    CASE(ADR): r[in->rd] = ((pc + 4) & ~3u) + in->imm; NEXT();
    CASE(MOVT): r[in->rd] = (r[in->rd] & 0xFFFF) | in->imm << 16; NEXT();

    CASE(B): next = pc + in->imm; NEXT();
    CASE(BCC): if (holds(in->x, nf, zf, cf, vf)) next = pc + in->imm; NEXT();
    CASE(BL): r[14] = next | 1; next = pc + in->imm; NEXT();
    CASE(BX): JUMP(in->rm == 15 ? pc + 4 : r[in->rm]); NEXT();
    CASE(BLX): {
        uint32_t to = r[in->rm];
        if (!(to & 1)) FAULT("jump to ARM code");
        r[14] = next | 1;
        next = to & ~1u;
        NEXT();
    }
    CASE(CBZ): if (!r[in->rn]) next = pc + 4 + in->imm; NEXT();
    CASE(CBNZ): if (r[in->rn]) next = pc + 4 + in->imm; NEXT();
    CASE(TBB): CASE(TBH): {
        uint32_t base = in->rn == 15 ? pc + 4 : r[in->rn], v;
        if (in->op == OP_TBB) READ(base + r[in->rm], 1, v);
        else READ(base + 2 * r[in->rm], 2, v);
        next = pc + 4 + 2 * v;
        NEXT();
    }

#define LOAD_CASES(name, size, type) \
    CASE(name##_I): { uint32_t v; READ(r[in->rn] + in->imm, size, v); r[in->rd] = (uint32_t)(type)v; NEXT(); } \
    CASE(name##_R): { uint32_t v; READ(r[in->rn] + (r[in->rm] << in->imm), size, v); r[in->rd] = (uint32_t)(type)v; NEXT(); }
#define STORE_CASES(name, size) \
    CASE(name##_I): WRITE(r[in->rn] + in->imm, size, r[in->rd]); NEXT(); \
    CASE(name##_R): WRITE(r[in->rn] + (r[in->rm] << in->imm), size, r[in->rd]); NEXT();
    LOAD_CASES(LDR, 4, uint32_t) LOAD_CASES(LDRH, 2, uint32_t) LOAD_CASES(LDRB, 1, uint32_t)
    LOAD_CASES(LDRSH, 2, int16_t) LOAD_CASES(LDRSB, 1, int8_t)
    STORE_CASES(STR, 4) STORE_CASES(STRH, 2) STORE_CASES(STRB, 1)
    CASE(LDR_L): {
        uint32_t at = (((pc + 4) & ~3u) + in->imm) & ~FLASH;
        if (at <= FLASH_SIZE - 4) memcpy(&r[in->rd], c->flash + at, 4);
        else { uint32_t v; READ(((pc + 4) & ~3u) + in->imm, 4, v); r[in->rd] = v; }
        NEXT();
    }
    CASE(LOAD): CASE(STORE): {                  /* x: 1 before, 2 writeback, 4 register offset */
        uint32_t base = in->rn == 15 ? (pc + 4) & ~3u : r[in->rn], v;
        uint32_t moved = base + (in->x & 4 ? r[in->rm] << in->imm : in->imm), at = in->x & 1 ? moved : base;
        if (in->op == OP_STORE) {
            if ((in->shift & 3) == 2) WRITE(at, 4, r[in->rd]);
            else if ((in->shift & 3) == 1) WRITE(at, 2, r[in->rd]);
            else WRITE(at, 1, r[in->rd]);
            if (in->x & 2) r[in->rn] = moved;
            NEXT();
        }
        switch (in->shift) {
        case 0: READ(at, 1, v); break;
        case 1: READ(at, 2, v); break;
        case 2: READ(at, 4, v); break;
        case 4: READ(at, 1, v); v = (uint32_t)(int8_t)v; break;
        default: READ(at, 2, v); v = (uint32_t)(int16_t)v; break;
        }
        if (in->x & 2) r[in->rn] = moved;
        if (in->rd == 15) JUMP(v);
        else r[in->rd] = v;
        NEXT();
    }
    CASE(LDM): CASE(STM): {
        uint32_t list = in->imm, n = (uint32_t)__builtin_popcount(list), base = r[in->rn];
        uint32_t at = in->s ? base - 4 * n : base, end = in->s ? at : base + 4 * n, v[16], i = 0;
        if (at & 3) FAULT(MISALIGNED);
        uint8_t *in_ram = at - RAM <= RAM_SIZE - 64 ? c->ram + (at - RAM) : NULL;
        if (in->op == OP_STM) {
            for (uint32_t rest = list; rest; rest &= rest - 1, i += 4) {
                uint32_t value = r[__builtin_ctz(rest)];
                if (in_ram) memcpy(in_ram + i, &value, 4);
                else WRITE(at + i, 4, value);
            }
            if (in->x) r[in->rn] = end;
            NEXT();
        }
        for (; i < n; i++) {
            if (in_ram) memcpy(&v[i], in_ram + 4 * i, 4);
            else READ(at + 4 * i, 4, v[i]);
        }
        if (list >> 15 && !(v[n - 1] & 1)) FAULT("jump to ARM code");
        if (in->x) r[in->rn] = end;
        i = 0;
        for (uint32_t rest = list & 0x7FFF; rest; rest &= rest - 1) r[__builtin_ctz(rest)] = v[i++];
        if (list >> 15) JUMP(v[n - 1]);
        NEXT();
    }
    CASE(LDRD): CASE(STRD): {
        uint32_t base = in->rn == 15 ? (pc + 4) & ~3u : r[in->rn], moved = base + in->imm, at = in->x & 1 ? moved : base;
        if (at & 3) FAULT(MISALIGNED);
        if (in->op == OP_LDRD) {
            uint32_t a, b;
            READ(at, 4, a);
            READ(at + 4, 4, b);
            if (in->x & 2) r[in->rn] = moved;
            r[in->rd] = a;
            r[in->rm] = b;
        } else {
            WRITE(at, 4, r[in->rd]);
            WRITE(at + 4, 4, r[in->rm]);
            if (in->x & 2) r[in->rn] = moved;
        }
        NEXT();
    }
    CASE(LDREX): {
        uint32_t at = r[in->rn] + in->imm, v;
        if (at & ((1u << in->x) - 1)) FAULT(MISALIGNED);
        if (in->x == 2) READ(at, 4, v); else if (in->x) READ(at, 2, v); else READ(at, 1, v);
        r[in->rd] = v;
        c->exclusive = (uint64_t)at << 1 | 1;
        NEXT();
    }
    CASE(STREX): {
        uint32_t at = r[in->rn] + in->imm, v = r[in->rm];
        if (at & ((1u << in->x) - 1)) FAULT(MISALIGNED);
        if (c->exclusive != ((uint64_t)at << 1 | 1)) { c->exclusive = 0; r[in->rd] = 1; NEXT(); }
        if (in->x == 2) WRITE(at, 4, v); else if (in->x) WRITE(at, 2, v); else WRITE(at, 1, v);
        c->exclusive = 0;
        r[in->rd] = 0;
        NEXT();
    }

#define ROTATED() (in->imm ? r[in->rm] >> in->imm | r[in->rm] << (32 - in->imm) : r[in->rm])
    CASE(SXTH): r[in->rd] = (uint32_t)(int16_t)ROTATED(); NEXT();
    CASE(SXTB): r[in->rd] = (uint32_t)(int8_t)ROTATED(); NEXT();
    CASE(UXTH): r[in->rd] = (uint16_t)ROTATED(); NEXT();
    CASE(UXTB): r[in->rd] = (uint8_t)ROTATED(); NEXT();
    CASE(REV): r[in->rd] = __builtin_bswap32(r[in->rm]); NEXT();
    CASE(REV16): { uint32_t v = __builtin_bswap32(r[in->rm]); r[in->rd] = v >> 16 | v << 16; NEXT(); }
    CASE(REVSH): r[in->rd] = (uint32_t)(int16_t)__builtin_bswap16((uint16_t)r[in->rm]); NEXT();
    CASE(RBIT): r[in->rd] = reversed_bits(r[in->rm]); NEXT();
    CASE(CLZ): r[in->rd] = r[in->rm] ? (uint32_t)__builtin_clz(r[in->rm]) : 32; NEXT();

    CASE(MUL): {
        uint32_t v = r[in->rn] * r[in->rm];
        r[in->rd] = v;
        if (in->s && FLAGS()) nf = zf = v;
        NEXT();
    }
    CASE(MLA): r[in->rd] = r[in->x] + r[in->rn] * r[in->rm]; NEXT();
    CASE(MLS): r[in->rd] = r[in->x] - r[in->rn] * r[in->rm]; NEXT();
    CASE(SMULL): CASE(UMULL): CASE(SMLAL): CASE(UMLAL): {
        uint64_t v = in->op == OP_SMULL || in->op == OP_SMLAL
                         ? (uint64_t)((int64_t)(int32_t)r[in->rn] * (int32_t)r[in->rm]) : (uint64_t)r[in->rn] * r[in->rm];
        if (in->op == OP_SMLAL || in->op == OP_UMLAL) v += (uint64_t)r[in->rd] << 32 | r[in->x];
        r[in->x] = (uint32_t)v;
        r[in->rd] = (uint32_t)(v >> 32);
        NEXT();
    }
    CASE(SDIV): {
        int32_t a = (int32_t)r[in->rn], b = (int32_t)r[in->rm];
        r[in->rd] = !b ? 0 : b == -1 ? 0u - (uint32_t)a : (uint32_t)(a / b);
        NEXT();
    }
    CASE(UDIV): r[in->rd] = r[in->rm] ? r[in->rn] / r[in->rm] : 0; NEXT();
    CASE(SBFX): r[in->rd] = (uint32_t)((int32_t)(r[in->rn] << (32 - in->imm - in->x)) >> (32 - in->x)); NEXT();
    CASE(UBFX): r[in->rd] = r[in->rn] << (32 - in->imm - in->x) >> (32 - in->x); NEXT();
    CASE(BFI): {
        uint32_t mask = (in->x == 32 ? ~0u : (1u << in->x) - 1) << in->imm;
        r[in->rd] = (r[in->rd] & ~mask) | ((in->rn == 15 ? 0 : r[in->rn]) << in->imm & mask);
        NEXT();
    }
    CASE(SSAT): CASE(USAT): {                   /* the sticky Q flag isn't kept */
        int32_t v = in->shift == ASR ? (int32_t)r[in->rn] >> in->imm : (int32_t)(r[in->rn] << in->imm);
        if (in->op == OP_SSAT) r[in->rd] = saturated(v, -(1LL << (in->x - 1)), (1LL << (in->x - 1)) - 1);
        else r[in->rd] = saturated(v, 0, (1LL << in->x) - 1);
        NEXT();
    }

    fault:
        c->post = POST_FAULT;
        c->fault_at = pc;
        left--;
        goto out;
done:                                                   /* the last instruction is complete */
    if (table == conditional && !fresh) it = it_after(it);
out:
    c->nf = nf; c->zf = zf; c->cf = cf; c->vf = vf; c->it = it;
    F(pc) = pc;
    F(ns) = ns0 + (double)(budget - left) * each;
    F(instructions) += (uint64_t)(budget - left);
    return (int)c->post;
}
