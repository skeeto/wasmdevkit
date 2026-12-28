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
    Str         text;   // as it was given,
    Str         folder; //   and the folder that it runs in
    Str         err;    // what is wrong with it, or null
    GuestConfig conf;   // args are the module's name and what is after it,
    b32        *quoted; //   and whether each is text for certain: Word.quoted
    Str         path;   // the module's, absolute
    Str         input;  // the file for its standard input, absolute, or null
};

struct Word {
    Str text;
    b32 quoted;  // from its first character on, so if it's digits it's still text
    b32 open;    // a quote in it isn't closed
    iz  end;     // where it does, in the command
};

struct Words {
    Slice<Word> words;
    Str         input;  // after a <,
    iz          from;   //   and where that is, up to the end of its file
    iz          to;
    Str         err;
};

static b32 wordgap(u8 c)  // a line break is part of a word
{
    return c==' ' || c=='\t';
}

// The next word of a command, from *i on, past the space before it. In
// quotes, "" is a quote too. Backslashes are only special before a quote.
static Word commandword(Arena *a, Str s, iz *i)
{
    Word r = {};
    Buf b(a, 32);
    b32 quoted = 0;
    r.quoted = *i<s.len && s[*i]=='"';
    for (; *i<s.len && (quoted || !wordgap(s[*i])); ++*i) {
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
    r.text = finish(&b);
    r.end  = *i;
    r.open = quoted;
    return r;
}

static Words commandwords(Arena *a, Str s)
{
    Words r    = {};
    b32   from = 0;  // a < awaits its file
    for (iz i = 0;;) {
        for (; i<s.len && wordgap(s[i]); i++) {}
        if (i == s.len) {
            break;
        }
        u8 c = s[i];
        if (c=='<' && !from) {
            from   = 1;
            r.from = i++;
            continue;
        } else if (c=='>' || c=='|' || c=='&' || c=='<') {
            Str is = takehead(cuthead(s, i), 1);
            r.err = concat(a, "This isn't a shell, so only <FILE works here. To pass it on, "
                              "put this in quotes: ", is);
            return r;
        }
        Word w = commandword(a, s, &i);
        if (from) {
            r.input = w.text;
            r.to    = w.end;
            from    = 0;
        } else {
            r.words = push(a, r.words, w);
        }
    }
    r.err = from ? Str("A file is missing after <.") : Str{};
    return r;
}

// Read a command that is to run in a folder.
static Command commandparse(Arena *a, Str folder, Str text)
{
    Command r = {};
    r.text   = clone(a, text);
    r.folder = clone(a, folder);
    Words w = commandwords(a, r.text);
    if (w.err.len) {
        r.err = w.err;
        return r;
    }
    swashm_Str *args   = alloc<swashm_Str>(a, w.words.len);
    b32        *quoted = alloc<b32>(a, w.words.len);
    for (iz i = 0; i < w.words.len; i++) {
        args[i]   = toswashm(w.words[i].text);
        quoted[i] = w.words[i].quoted;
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
    r.conf   = c.conf;
    r.quoted = quoted + (r.conf.args - args);
    r.path   = normpath(a, folder, fromswashm(c.path), WINPATHS);
    r.input  = w.input.data ? normpath(a, folder, w.input, WINPATHS) : Str{};
    for (i32 i = 0; i < r.conf.nmounts; i++) {
        GuestMount *m = &r.conf.mounts[i];
        m->host = toswashm(normpath(a, folder, fromswashm(m->host), WINPATHS));
    }
    r.conf.input = toswashm(r.input);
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

// What a command, which has no mistake, says after the module's name.
static Str commandcall(Arena *a, Command *c)
{
    Words w    = commandwords(a, c->text);
    iz    beg  = w.words[w.words.len - c->conf.nargs].end;
    b32   in   = w.from >= beg;  // the input is among that
    Str   head = trim(span(c->text.data+beg, c->text.data+(in ? w.from : c->text.len)));
    Str   tail = in ? trim(cuthead(c->text, w.to)) : Str{};
    return !head.len ? tail : !tail.len ? head : concat(a, concat(a, head, " "), tail);
}

// The same command with something else there: an export, and its arguments.
// The command's input stays, unless they have one too. A quote that they leave
// open is closed before that.
static Str commandcalling(Arena *a, Command *c, Str call)
{
    Words w   = commandwords(a, c->text);
    Words k   = commandwords(a, call);
    iz    beg = w.words[w.words.len - c->conf.nargs].end;
    Buf   b(a, c->text.len+call.len+8);
    print(&b, takehead(c->text, beg));
    print(&b, call.len ? Str(" ") : Str{});
    print(&b, call);
    if (w.from>=beg && !k.input.data) {
        b32 open = k.words.len && k.words[k.words.len-1].open;
        for (iz i = call.len; open && call[i-1]=='\\'; i--) {
            putbyte(&b, '\\');  // twice before a quote
        }
        print(&b, open ? Str("\" ") : Str(" "));
        print(&b, span(c->text.data+w.from, c->text.data+w.to));
    }
    return finish(&b);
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

// The float nearest to a decimal number, of 64 bits if wide, else of 32: its
// bits. Digits are a whole number's, times 10^e10. By whole numbers, so that
// it's exact: those take up to 1,227 bits here, for 39 digits and the least
// exponent.
static_assert(sizeof(DwBig)*8 >= 1227);
static u64 nearest(Str digits, i32 e10, b32 wide)
{
    i32   size = wide ? 53 : 24;            // bits of a mantissa,
    i32   low  = wide ? -1022 : -126;       // and the least exponent
    i32   high = wide ? 1023 : 127;
    DwBig num  = {};
    DwBig den  = {};
    den.w[0] = 1;
    for (iz i = 0; i < digits.len; i++) {
        DwBig d = {};
        d.w[0] = (u32)(digits[i] - '0');
        bigscale(&num, 10, 1);
        bigadd(&num, &d, 1);
    }
    DwBig zero = {};
    if (!bigcompare(&num, &zero)) {
        return 0;
    }
    bigscale(e10<0 ? &den : &num, 10, e10<0 ? -e10 : e10);
    i32 e = 0;  // num/den * 2^e, and that quotient in [1, 2)
    for (; bigcompare(&num, &den) < 0; e--) {
        bigscale(&num, 2, 1);
    }
    for (DwBig t = den;; den = t, e++) {
        bigscale(&t, 2, 1);
        if (bigcompare(&num, &t) < 0) {
            break;
        }
    }
    i32 n = e<low ? size-(low-e) : size;    // a small one has fewer bits
    u64 m = 0;
    if (n < 0) {
        return 0;
    }
    for (i32 i = 0; i < n; i++) {
        b32 bit = bigcompare(&num, &den) >= 0;
        m = m<<1 | (u64)bit;
        if (bit) {
            bigadd(&num, &den, -1);
        }
        bigscale(&num, 2, 1);
    }
    i32 rest = bigcompare(&num, &den);      // to a half of its last bit
    m += rest>0 || (!rest && m&1);
    u64 inf = (u64)(high+high+1) << (size-1);
    u64 r   = e<low ? m : ((u64)(e+high-1) << (size-1)) + m;
    return e>high || r>inf ? inf : r;
}

static Number parsereal(Str s, b32 wide)
{
    enum : i32 { DIGITS = 38, FAR = 100000 };
    Number r   = {};
    b32    neg = s.len && s[0]=='-';
    Str    is  = cuthead(s, s.len && (s[0]=='-' || s[0]=='+'));
    u8     digits[DIGITS+1];
    i32    n   = 0;
    i32    e10 = 0;
    b32    any = 0;
    b32    dot = 0;
    iz     i   = 0;
    if (equalfold(is, "inf") || equalfold(is, "infinity")) {
        r.bits = wide ? (u64)0x7ff<<52 : 0x7f800000;
        r.ok   = 1;
    } else if (equalfold(is, "nan")) {
        r.bits = wide ? (u64)0xfff<<51 : 0x7fc00000;
        r.ok   = 1;
    }
    for (; !r.ok && i<is.len && (digit(is[i]) || (is[i]=='.' && !dot)); i++) {
        if (is[i] == '.') {
            dot = 1;
            continue;
        }
        any  = 1;
        e10 -= dot;
        if (n < DIGITS) {
            digits[n] = is[i];
            n += n || is[i]!='0';
        } else {
            e10++;
            if (n==DIGITS && is[i]!='0') {  // what is past those only breaks a tie
                digits[n++] = '1';
                e10--;
            }
        }
    }
    if (any && i<is.len && lowercase(is[i])=='e') {
        Str x    = cuthead(is, i+1);
        b32 less = x.len && x[0]=='-';
        x = cuthead(x, x.len && (x[0]=='-' || x[0]=='+'));
        i32 v = 0;
        any = x.len > 0;
        i   = is.len;
        for (iz k = 0; k<x.len && any; k++) {
            any = digit(x[k]);
            v   = v<FAR ? v*10 + (x[k] - '0') : v;
        }
        e10 += less ? -v : v;
    }
    if (any && i==is.len) {
        i32 top = n + e10;  // it's less than 10^top
        r.ok   = 1;
        r.bits = !n || top<-330 ? 0
               : top>310        ? (wide ? (u64)0x7ff<<52 : 0x7f800000)
                                : nearest({digits, n}, e10, wide);
    }
    r.bits |= r.ok && neg ? (u64)1 << (wide ? 63 : 31) : 0;
    return r;
}

static b32 isnumber(swashm_Type t)
{
    return t==SWASHM_I32 || t==SWASHM_I64 || t==SWASHM_F32 || t==SWASHM_F64;
}

// Read a number of a type. Not ok if it isn't one, or the type isn't a
// number's.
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
            print(b, " (");
            dwhex(b, bits);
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
// A number is itself. Any other is bytes that go in the module's memory, with
// a zero after them, and what is passed is their address: @FILE is a file's,
// [N] is so many zeros, and anything else is the text as it is, as is what
// begins with a quote. A file with a space is so @"FILE". What begins as a
// number does but isn't one is a mistake.

enum : iz { ARG_BYTES = (iz)1<<30, ARG_COUNT = 32 };

struct ExportArgs {
    swashm_Val vals[ARG_COUNT];
    i32        n;
    Str        bytes[ARG_COUNT];  // null for a number
    iz         offs[ARG_COUNT];   // where in all those,
    iz         need;              //   and how many bytes they are, 0 for none
    Str        err;
};

static ExportArgs exportargs(Os *os, Arena *a, Str folder, swashm_Str *args, b32 *quoted,
                             i32 n, swashm_Port *exp, b32 addr64)
{
    swashm_Type      ptr = addr64 ? SWASHM_I64 : SWASHM_I32;
    ExportArgs       r   = {};
    swashm_Signature sig = exp->type.sig;
    Buf              b(a, 256);
    if (sig.nparams > countof(r.vals)) {
        print(&b, fromswashm(exp->name));
        print(&b, " takes more arguments than can be given here, which is ");
        print(&b, (i64)countof(r.vals));
        r.err = finish(&b);
        return r;
    } else if (n != sig.nparams) {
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
        b32         raw = quoted[i] && t==ptr;
        Number      num = raw ? Number{} : parsenumber(s, t);
        b32         odd = !raw && s.len>0 && digit(s[s.len>1 && (s[0]=='-' || s[0]=='+')]);
        r.vals[i] = numberval(t, num.bits);
        if (num.ok) {
            continue;
        } else if (t!=ptr || odd) {
            print(&b, "Argument ");
            print(&b, (i64)i+1);
            print(&b, " must be of type ");
            print(&b, typenameof(t));
            print(&b, isnumber(t) ? Str(", which this isn't: ") : Str(", which can't be given: "));
            print(&b, s);
            print(&b, t==ptr ? Str(". In quotes it's text.") : Str{});
            r.err = finish(&b);
            return r;
        }
        iz     size  = s.len;
        Number zeros = !raw && s.len>2 && s[0]=='[' && s[s.len-1]==']'
                     ? parsewhole(cuttail(cuthead(s, 1), 1), 40) : Number{};
        r.bytes[i] = s;
        if (zeros.ok) {
            size = (iz)zeros.bits;
            r.bytes[i].len = 0;
        } else if (!raw && s.len>1 && s[0]=='@') {
            Str path = normpath(a, folder, cuthead(s, 1), WINPATHS);
            r.bytes[i] = os_readfile(os, a, path);
            size       = r.bytes[i].len;
            if (!r.bytes[i].data) {
                r.err = concat(a, "Can't read ", path);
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
