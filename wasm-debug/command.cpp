// command.cpp: the command that the user runs, and values as text
//
// A command is one line, as a shell's, less the program's own name:
//
//   [OPTION]... FILE.wasm [ARG]... [<FILE]
//
// Its words are split by the rules of Windows's C runtimes, so that what
// works in a shell here works there too. The options are wasm-run's. If the
// module has no _start, the first ARG is an export, and the rest are for
// that.
//
// This is free and unencumbered software released into the public domain.

struct Command {
    Str         text;   // as it was given
    Str         err;    // what is wrong with it, or null
    GuestConfig conf;   // args are the module's name and what is after it
    Str         path;   // the module's, absolute
    Str         input;  // the file for its standard input, absolute, or null
};

struct Words {
    Slice<Str> words;
    Str        input;  // after a <
    Str        err;
};

// The next word of a command, from *i on, past the space before it. In
// quotes, "" is a quote too. Backslashes are only special before a quote.
static Str commandword(Arena *a, Str s, iz *i)
{
    Buf b(a, s.len - *i + 1);
    b32 quoted = 0;
    for (; *i<s.len && (quoted || !whitespace(s[*i])); ++*i) {
        iz n = 0;
        for (; *i+n<s.len && s[*i+n]=='\\'; n++) {}
        if (*i+n<s.len && s[*i+n]=='"') {
            for (iz k = 0; k < n/2; k++) {
                putbyte(&b, '\\');
            }
            *i += n;
            if (n & 1) {
                putbyte(&b, '"');
            } else if (quoted && *i+1<s.len && s[*i+1]=='"') {
                putbyte(&b, '"');
                ++*i;
            } else {
                quoted = !quoted;
            }
        } else if (n) {
            print(&b, takehead(cuthead(s, *i), n));
            *i += n - 1;
        } else {
            putbyte(&b, s[*i]);
        }
    }
    return finish(&b);
}

static Words commandwords(Arena *a, Str s)
{
    Words r    = {};
    b32   from = 0;  // a < awaits its file
    for (iz i = 0;;) {
        for (; i<s.len && whitespace(s[i]); i++) {}
        if (i == s.len) {
            break;
        }
        u8 c = s[i];
        if (c=='<' && !from) {
            from = 1;
            i++;
            continue;
        } else if (c=='>' || c=='|' || c=='&' || c=='<') {
            r.err = concat(a, "This isn't a shell, but for < and a file. To pass it on, "
                              "quote this: ", takehead(cuthead(s, i), 1));
            return r;
        }
        Str w = commandword(a, s, &i);
        if (from) {
            r.input = w;
            from    = 0;
        } else {
            r.words = push(a, r.words, w);
        }
    }
    r.err = from ? Str("A file is missing after <.") : Str{};
    return r;
}

// Read a command, that is to run in a folder. It takes a KiB or so for each
// word.
static Command commandparse(Arena *a, Str folder, Str text)
{
    Command r = {};
    r.text = clone(a, text);
    Words w = commandwords(a, r.text);
    if (w.err.len) {
        r.err = w.err;
        return r;
    }
    swashm_Str *args = alloc<swashm_Str>(a, w.words.len);
    for (iz i = 0; i < w.words.len; i++) {
        args[i] = {w.words[i].data, w.words[i].len};
    }
    i32          n    = (i32)w.words.len;
    iz           need = guestcommandsize(args, n);
    GuestCommand c    = guestcommand(args, n, alloc<byte>(a, need), need);
    if (c.message.len) {
        Str why = fromswashm(c.message);
        r.err = clone(a, why);
        r.err[0] = (u8)(r.err[0]>='a' && r.err[0]<='z' ? r.err[0]-32 : r.err[0]);
        return r;
    }
    r.conf  = c.conf;
    r.path  = normpath(a, folder, fromswashm(c.path), 1);
    r.input = w.input.data ? normpath(a, folder, w.input, 1) : Str{};
    return r;
}

// A word as a command has it, in quotes if it needs them.
static void printword(Buf *b, Str s)
{
    b32 plain = s.len>0 && !cpin("<>|&", s[0]);
    for (iz i = 0; i < s.len; i++) {
        plain &= !whitespace(s[i]) && s[i]!='"';
    }
    if (plain) {
        print(b, s);
        return;
    }
    putbyte(b, '"');
    for (iz i = 0; i <= s.len; i++) {
        iz n = 0;
        for (; i+n<s.len && s[i+n]=='\\'; n++) {}
        b32 before = i+n==s.len || s[i+n]=='"';
        for (iz k = 0; k < n<<before; k++) {
            putbyte(b, '\\');
        }
        i += n;
        if (i < s.len) {
            print(b, s[i]=='"' ? Str("\\\"") : takehead(cuthead(s, i), 1));
        }
    }
    putbyte(b, '"');
}


// Values

struct Number {
    u64 bits;
    b32 ok;
};

// An integer of so many bits, decimal or 0x hex, with a sign or without:
// from the least that is signed to the most that isn't.
static Number parsewhole(Str s, i32 bits)
{
    Number r   = {};
    b32    neg = s.len && s[0]=='-';
    iz     i   = s.len && (s[0]=='-' || s[0]=='+');
    b32    hex = i+2<s.len && s[i]=='0' && lowercase(s[i+1])=='x';
    u64    max = (u64)-1 >> (64-bits);
    i += 2*hex;
    if (i == s.len) {
        return r;
    }
    u64 v = 0;
    for (; i < s.len; i++) {
        u8  c = lowercase(s[i]);
        i32 d = digit(c) ? c-'0' : hex && c>='a' && c<='f' ? c-'a'+10 : -1;
        if (d<0 || v>(max-(u64)d)/(hex ? 16 : 10)) {
            return r;
        }
        v = v*(hex ? 16 : 10) + (u64)d;
    }
    if (neg && v>max/2+1) {
        return r;
    }
    r.bits = (neg ? -v : v) & max;
    r.ok   = 1;
    return r;
}

static Number parsereal(Str s, b32 wide)
{
    Number r   = {};
    b32    neg = s.len && s[0]=='-';
    Str    is  = cuthead(s, s.len && (s[0]=='-' || s[0]=='+'));
    f64    v   = 0;
    if (equalfold(is, "inf") || equalfold(is, "infinity")) {
        v = __builtin_inf();
    } else if (equalfold(is, "nan")) {
        v = __builtin_nan("");
    } else {
        Float f = parsefloat(is);
        if (!f.ok) {
            return r;
        }
        v = f.val;
    }
    v = neg ? -v : v;
    if (wide) {
        __builtin_memcpy(&r.bits, &v, 8);
    } else {
        f32 n = (f32)v;
        __builtin_memcpy(&r.bits, &n, 4);
    }
    r.ok = 1;
    return r;
}

// A number of a type, for what is one.
static Number parsenumber(Str s, swashm_Type t)
{
    switch (t) {
    case SWASHM_I32: return parsewhole(s, 32);
    case SWASHM_I64: return parsewhole(s, 64);
    case SWASHM_F32: return parsereal(s, 0);
    case SWASHM_F64: return parsereal(s, 1);
    }
    return {};
}

static swashm_Val numberval(swashm_Type t, u64 bits)
{
    swashm_Val r = {t, {}};
    if (t==SWASHM_I32 || t==SWASHM_F32) {
        r.as.f32 = (u32)bits;
    } else {
        r.as.f64 = bits;
    }
    return r;
}

static Str typenameof(swashm_Type t)
{
    switch (t) {
    case SWASHM_I32:       return "i32";
    case SWASHM_I64:       return "i64";
    case SWASHM_F32:       return "f32";
    case SWASHM_F64:       return "f64";
    case SWASHM_V128:      return "v128";
    case SWASHM_FUNCREF:   return "funcref";
    case SWASHM_EXTERNREF: return "externref";
    }
    return "reference";
}

// A value for the user to read, with hex an integer in that too, if it's not
// a small one.
static void printval(Buf *b, swashm_Val v, b32 hex)
{
    f32 real  = 0;
    f64 wide  = 0;
    i64 whole = v.type==SWASHM_I32 ? v.as.i32 : v.as.i64;
    switch (v.type) {
    case SWASHM_I32:
    case SWASHM_I64:
        print(b, whole);
        if (hex && (whole<-99 || whole>99)) {
            u64 bits = v.type==SWASHM_I32 ? (u32)v.as.i32 : (u64)whole;
            print(b, " (0x");
            printhex(b, bits, hexdigits(bits));
            print(b, ")");
        }
        break;
    case SWASHM_F32:
        __builtin_memcpy(&real, &v.as.f32, 4);
        dwfloat(b, real, 4);
        break;
    case SWASHM_F64:
        __builtin_memcpy(&wide, &v.as.f64, 8);
        dwfloat(b, wide, 8);
        break;
    case SWASHM_V128:
        print(b, "0x");
        for (i32 i = 15; i >= 0; i--) {
            printhex(b, v.as.v128.bytes[i], 2);
        }
        break;
    default:
        print(b, v.as.ref ? Str("a ") : Str("null"));
        print(b, v.as.ref ? typenameof(v.type) : Str{});
    }
}

static void printvals(Buf *b, swashm_Val *v, iz n, b32 hex)
{
    for (iz i = 0; i < n; i++) {
        print(b, i ? Str(", ") : Str{});
        printval(b, v[i], hex);
    }
}


// Arguments of an export
//
// A number is itself. Any other is bytes that go in pages added to the
// module's memory, with a zero after them, and what is passed is their
// address: @FILE is a file's, [N] is so many zeros, and anything else is
// the text as it is.

enum : iz { ARG_BYTES = (iz)1 << 30 };

struct ExportArgs {
    swashm_Val vals[32];
    i32        n;
    Str        bytes[32];  // null for a number
    iz         offs[32];   // where in the pages
    iz         need;       // bytes of those, 0 for none
    Str        err;
};

static ExportArgs exportargs(Os *os, Arena *a, Str folder, swashm_Str *args, i32 n,
                             swashm_Port *exp, b32 addr64)
{
    ExportArgs       r   = {};
    swashm_Signature sig = exp->type.sig;
    Buf              b(a, 256);
    if (n!=sig.nparams || n>countof(r.vals)) {
        print(&b, fromswashm(exp->name));
        print(&b, " takes ");
        print(&b, (i64)sig.nparams);
        print(&b, sig.nparams==1 ? Str(" argument") : Str(" arguments"));
        for (i32 i = 0; i < sig.nparams; i++) {
            print(&b, i ? Str(", ") : Str(": "));
            print(&b, typenameof(sig.params[i]));
        }
        print(&b, ".");
        r.err = finish(&b);
        return r;
    }
    r.n = n;
    for (i32 i = 0; i < n; i++) {
        Str         s   = fromswashm(args[i]);
        swashm_Type t   = sig.params[i];
        Number      num = parsenumber(s, t);
        r.vals[i] = numberval(t, num.bits);
        if (num.ok) {
            continue;
        } else if (t != (addr64 ? SWASHM_I64 : SWASHM_I32)) {
            print(&b, "Argument ");
            print(&b, (i64)i+1);
            print(&b, " is to be an ");
            print(&b, typenameof(t));
            print(&b, t==SWASHM_I32 || t==SWASHM_I64 || t==SWASHM_F32 || t==SWASHM_F64
                      ? Str(", which this isn't: ") : Str(", which can't be given here: "));
            print(&b, s);
            r.err = finish(&b);
            return r;
        }
        iz     size  = s.len;
        Number zeros = s.len>2 && s[0]=='[' && s[s.len-1]==']'
                     ? parsewhole(cuttail(cuthead(s, 1), 1), 40) : Number{};
        r.bytes[i] = s;
        if (zeros.ok) {
            size = (iz)zeros.bits;
            r.bytes[i].len = 0;
        } else if (s.len>1 && s[0]=='@') {
            Str path = normpath(a, folder, cuthead(s, 1), 1);
            r.bytes[i] = os_readfile(os, a, path);
            size       = r.bytes[i].len;
            if (!r.bytes[i].data) {
                r.err = concat(a, "This can't be read: ", path);
                return r;
            }
        }
        if (size > ARG_BYTES-r.need) {
            r.err = "There are more bytes in these arguments than fit in a memory.";
            return r;
        }
        r.offs[i] = r.need;
        r.need   += (size + 1 + 15) & ~(iz)15;
    }
    return r;
}
