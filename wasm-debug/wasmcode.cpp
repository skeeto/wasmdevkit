// wasmcode.cpp: a function's instructions, decoded, and its blocks
//
// By Swashm's own table of them, so that all it takes are known here. What a
// module's validation has checked isn't checked again, but nothing here reads
// past the module's end.
//
// This is free and unencumbered software released into the public domain.

enum : u8 {  // what an instruction has beside its opcode, as in that table
    IMM_NONE, IMM_BLOCKTYPE, IMM_LABEL, IMM_BRTABLE, IMM_FUNC, IMM_TYPE, IMM_CALLI, IMM_SELECTT,
    IMM_LOCAL, IMM_GLOBAL, IMM_TABLE, IMM_MEMARG0, IMM_MEMARG1, IMM_MEMARG2, IMM_MEMARG3,
    IMM_MEMARG4, IMM_MEMIDX, IMM_I32, IMM_I64, IMM_F32, IMM_F64, IMM_REFTYPE, IMM_MEMINIT,
    IMM_DATA, IMM_MEMCOPY, IMM_MEMFILL, IMM_TABLEINIT, IMM_ELEM, IMM_TABLECOPY, IMM_V128,
    IMM_SHUFFLE, IMM_LANE16, IMM_LANE8, IMM_LANE4, IMM_LANE2, IMM_MEMLANE0, IMM_MEMLANE1,
    IMM_MEMLANE2, IMM_MEMLANE3, IMM_TAG, IMM_TRYTABLE, IMM_FIELD, IMM_TYPENUM, IMM_TYPEDATA,
    IMM_TYPEELEM, IMM_TYPETYPE, IMM_HEAPTYPE, IMM_BRCAST,
};

struct OpRow {
    u8  prefix;
    u32 code;
    u8  imm;   // IMM_*
    Str text;  // its mnemonic
    Str sig;   // "params:results", a letter for each, or empty if they vary
};

static OpRow const oprows[] = {
#define WASMOP(NAME, PREFIX, CODE, TEXT, IMM, SIG, FEATURE, IROP, IMMOP, CLASS) \
    {PREFIX, CODE, IMM_##IMM, TEXT, SIG},
#include "src/wasmops.inc"
#undef WASMOP
};

enum : u32 { OPS_CODES = 512 };  // of a prefix

struct OpMap {
    unsigned short rows[4][OPS_CODES];  // in oprows, plus 1, by prefix and code
};

static i32 opprefix(u8 first)
{
    switch (first) {
    case 0xfb: return 1;
    case 0xfc: return 2;
    case 0xfd: return 3;
    }
    return 0;
}

static OpMap *opmap(Arena *a)
{
    OpMap *m = alloc<OpMap>(a);
    for (iz i = 0; i < countof(oprows); i++) {
        if (oprows[i].code < OPS_CODES) {
            m->rows[opprefix(oprows[i].prefix)][oprows[i].code] = (unsigned short)(i + 1);
        }
    }
    return m;
}

enum : u32 {  // more of them than plugdebug.cpp has, for Inst.op
    WASM_NOP       = 0x01, WASM_SELECT     = 0x1b, WASM_SELECTT    = 0x1c, WASM_LOCALGET  = 0x20,
    WASM_GLOBALGET = 0x23, WASM_GLOBALSET  = 0x24, WASM_I32LOAD    = 0x28, WASM_I64LOAD32 = 0x35,
    WASM_I32STORE  = 0x36, WASM_I64STORE32 = 0x3e, WASM_I32CONST   = 0x41, WASM_I64CONST  = 0x42,
    WASM_I32EQZ    = 0x45, WASM_I64EQZ     = 0x50, WASM_WRAP       = 0xa7, WASM_EXTEND    = 0xac,
    WASM_EXTENDU   = 0xad, WASM_REFNULL    = 0xd0, WASM_REFISNULL  = 0xd1, WASM_REFFUNC   = 0xd2,
    WASM_NONNULL   = 0xd4,
};

enum : i64 {      // what a block has that names no type by its index
    BLOCK_NONE  = -2,
    BLOCK_VALUE = -1,  // it gives one, and takes nothing
};

struct Inst {
    iz     at;    // its offset in the file,
    iz     next;  //   and the next one's, 0 if it can't be decoded
    u32    op;    // its opcode, that of a prefix with the prefix above bit 16
    OpRow *row;
    u64    a;     // what it has first: an index, a constant, a memory,
    u64    b;     //   and then: a table, a memory access's offset
    iz     vec;   // where the list of a br_table or a try_table is
    i64    type;  // of a block: its index, or BLOCK_*
};

static void instvaltype(DwCur *c)
{
    u64 b = dwint(c, 1);
    if (b==0x63 || b==0x64) {  // a reference's, of two parts
        dwsleb(c);
    }
}

static i64 instblocktype(DwCur *c)
{
    u8 b = c->at<c->b.len ? c->b[c->at] : (u8)0x40;
    if ((b & 0xc0) != 0x40) {
        return dwsleb(c);
    }
    instvaltype(c);
    return b==0x40 ? BLOCK_NONE : BLOCK_VALUE;
}

// What a try_table's list has next.
struct InstCatch {
    u8  kind;   // catch, catch_ref, catch_all, catch_all_ref
    u64 tag;
    u64 label;
};

static InstCatch instcatch(DwCur *c)
{
    InstCatch r = {};
    r.kind  = (u8)dwint(c, 1);
    r.tag   = r.kind<2 ? dwuleb(c) : 0;
    r.label = dwuleb(c);
    return r;
}

static Inst instat(OpMap *ops, Str wasm, iz at)
{
    Inst  r     = {};
    DwCur c     = {wasm, at};
    u8    first = (u8)dwint(&c, 1);
    i32   slot  = opprefix(first);
    u64   op    = slot ? dwuleb(&c) : first;
    r.at   = at;
    r.type = BLOCK_NONE;
    if (c.bad || op>=OPS_CODES || !ops->rows[slot][op]) {
        return r;
    }
    r.row = (OpRow *)oprows + ops->rows[slot][op] - 1;
    r.op  = slot ? (u32)first<<16 | (u32)op : (u32)op;
    switch (r.row->imm) {
    case IMM_NONE:
        break;
    case IMM_BLOCKTYPE:
        r.type = instblocktype(&c);
        break;
    case IMM_TRYTABLE:
        r.type = instblocktype(&c);
        r.vec  = c.at;
        r.a    = dwuleb(&c);
        for (u64 i = 0; i<r.a && !c.bad; i++) {
            instcatch(&c);
        }
        break;
    case IMM_BRTABLE:
        r.vec = c.at;
        r.a   = dwuleb(&c);
        for (u64 i = 0; i<=r.a && !c.bad; i++) {
            dwuleb(&c);
        }
        break;
    case IMM_SELECTT:
        r.a = dwuleb(&c);
        for (u64 i = 0; i<r.a && !c.bad; i++) {
            instvaltype(&c);
        }
        break;
    case IMM_I32: case IMM_I64: case IMM_REFTYPE: case IMM_HEAPTYPE:
        r.a = (u64)dwsleb(&c);
        break;
    case IMM_F32:
        r.a = dwint(&c, 4);
        break;
    case IMM_F64:
        r.a = dwint(&c, 8);
        break;
    case IMM_V128: case IMM_SHUFFLE:
        dwbytes(&c, 16);
        break;
    case IMM_MEMARG0: case IMM_MEMARG1: case IMM_MEMARG2: case IMM_MEMARG3: case IMM_MEMARG4:
    case IMM_MEMLANE0: case IMM_MEMLANE1: case IMM_MEMLANE2: case IMM_MEMLANE3:
        r.a = dwuleb(&c)&0x40 ? dwuleb(&c) : 0;
        r.b = dwuleb(&c);
        dwbytes(&c, r.row->imm >= IMM_MEMLANE0);
        break;
    case IMM_LANE16: case IMM_LANE8: case IMM_LANE4: case IMM_LANE2:
        dwbytes(&c, 1);
        break;
    case IMM_CALLI: case IMM_MEMINIT: case IMM_TABLEINIT: case IMM_MEMCOPY: case IMM_TABLECOPY:
    case IMM_FIELD: case IMM_TYPENUM: case IMM_TYPEDATA: case IMM_TYPEELEM: case IMM_TYPETYPE:
        r.a = dwuleb(&c);
        r.b = dwuleb(&c);
        break;
    case IMM_BRCAST:
        dwbytes(&c, 1);
        r.a = dwuleb(&c);
        dwsleb(&c);
        dwsleb(&c);
        break;
    default:  // an index
        r.a = dwuleb(&c);
    }
    r.next = c.bad ? 0 : c.at;
    return r;
}

// How many values it takes and gives, for one whose types don't vary.
struct InstArity {
    i32 params;
    i32 results;
};

static InstArity instarity(Inst *i)
{
    Str       s = i->row->sig;
    iz        n = find(s, ":");
    InstArity r = {};
    r.params  = n<0 ? 0 : (i32)n;
    r.results = n<0 ? 0 : (i32)(s.len-n-1);
    return r;
}


// Blocks

struct InstBlock {
    iz  begin;     // its opcode's offset, -1 for the function's own,
    iz  body;      // its first instruction's,
    iz  other;     // its else's, or 0,
    iz  end;       //   and its end's
    i32 up;        // the block that it's in, -1 for the function's
    u32 op;
    i32 nparams;
    i32 nresults;
    iz  vec;       // of a try_table, what it catches
};

// A function's blocks, in the order that they begin, its own the first. None
// if it can't be decoded, or there's no room.
static Slice<InstBlock> instblocks(Arena *a, OpMap *ops, Str wasm, swashm_Module *m,
                                   swashm_DebugFunc f)
{
    Slice<InstBlock> r = {};
    InstBlock      own = {};
    own.begin    = -1;
    own.body     = (iz)f.start;
    own.up       = -1;
    own.op       = WASM_BLOCK;
    own.nresults = swashm_modulesig(m, f.typeidx).nresults;
    r = push(a, r, own);
    i32 in = 0;
    for (iz at = own.body; in >= 0;) {
        Inst i = instat(ops, wasm, at);
        if (!i.next || at>=(iz)(f.body+f.size) || !fits(a, 2*(r.cap+8)*(iz)sizeof(InstBlock))) {
            return {};
        }
        switch (i.op) {
        case WASM_BLOCK: case WASM_LOOP: case WASM_IF: case WASM_TRYTABLE: {
            InstBlock b = {};
            b.begin    = at;
            b.body     = i.next;
            b.up       = in;
            b.op       = i.op;
            b.vec      = i.vec;
            b.nresults = i.type == BLOCK_VALUE;
            if (i.type >= 0) {
                swashm_Signature sig = swashm_modulesig(m, (swashm_Size)i.type);
                b.nparams  = sig.nparams;
                b.nresults = sig.nresults;
            }
            in = (i32)r.len;
            r  = push(a, r, b);
        } break;
        case WASM_ELSE:
            r[in].other = at;
            break;
        case WASM_END:
            r[in].end = at;
            in        = r[in].up;
            break;
        }
        at = i.next;
    }
    return r;
}

// The innermost block around the instruction at an offset. Its own opcode is
// outside of it, its end inside.
static i32 instblockat(Slice<InstBlock> b, iz at)
{
    iz lo = 0;  // the last that begins before
    for (iz hi = b.len; hi-lo > 1;) {
        iz mid = lo + (hi - lo)/2;
        if (b[mid].begin < at) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    i32 r = (i32)lo;
    for (; r>0 && b[r].end<at; r = b[r].up) {}
    return r;
}


// Exports

struct WasmExport {
    Str name;
    i32 index;  // among all of its kind in the module
};

// A module's exports of a kind: 0 for functions, 4 for tags.
static Slice<WasmExport> wasmexports(Str wasm, Arena *a, u64 kind)
{
    Slice<WasmExport> r = {};
    DwCur             c = {wasm, 8};
    while (c.at<c.b.len && !c.bad) {
        u64 id   = dwint(&c, 1);
        Str body = dwbytes(&c, dwuleb(&c));
        if (id != 7) {
            continue;
        }
        DwCur e = {body, 0};
        for (u64 n = dwuleb(&e); n && !e.bad; n--) {
            Str name = dwbytes(&e, dwuleb(&e));
            u64 is   = dwint(&e, 1);
            u64 i    = dwuleb(&e);
            if (is==kind && i<0x7fffffff && !e.bad) {
                r = push(a, r, WasmExport{name, (i32)i});
            }
        }
        break;
    }
    return r;
}

// The index of a global by its name, or -1.
static i32 globalnamed(swashm_Module *m, Str name)
{
    enum : u64 { GLOBALS = 7 };  // of the name section
    for (iz i = 0; i < swashm_customcount(m); i++) {
        swashm_Custom s = swashm_customat(m, i);
        DwCur         c = {fromswashm(s.data), 0};
        while (fromswashm(s.name)=="name" && c.at<c.b.len && !c.bad) {
            u64   id = dwint(&c, 1);
            DwCur e  = {dwbytes(&c, dwuleb(&c)), 0};
            for (u64 n = id==GLOBALS ? dwuleb(&e) : 0; n && !e.bad; n--) {
                u64 at = dwuleb(&e);
                if (dwbytes(&e, dwuleb(&e))==name && at<0x7fffffff) {
                    return (i32)at;
                }
            }
        }
    }
    return -1;
}
