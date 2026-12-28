// highlight.cpp: colors for C and C++ source, and for code as text
//
// Cut from prospero's src/highlight.cpp and langs.cpp: the class names,
// the token sink, and the lexer it shares between languages, with only
// what C and C++ need of it, plus raw strings and digit separators. A
// file is lexed whole, once, as it is opened, since a block comment or
// a raw string spans lines. Tokens cover the code exactly, in order.
// This is free and unencumbered software released into the public domain.

enum {
    HL_PLAIN,
    HL_COMMENT,
    HL_KEYWORD,
    HL_TYPE,
    HL_STRING,
    HL_NUMBER,
    HL_PREPROC,
    HL_VAR,
    HL_FUNC,
    HL_INPUT,   // the console's: what the program was given,
    HL_ERROR,   // and what it wrote to standard error
    HL_COUNT,
};

// A run of code in one class: code[beg..end).
struct HlTok {
    i32 beg;
    i32 end;
    i32 cls;
};

struct Hl {
    Arena        *perm;
    Slice<HlTok>  toks;
    Str           s;
    iz            i;     // scan position
    iz            done;  // code before this position has been emitted
};

static void hlemit(Hl *x, iz end, i32 cls)
{
    if (end == x->done) {
        return;
    }
    if (x->toks.len && x->toks[x->toks.len-1].cls==cls) {
        x->toks[x->toks.len-1].end = (i32)end;
    } else {
        HlTok t = {(i32)x->done, (i32)end, cls};
        x->toks = push(x->perm, x->toks, t);
    }
    x->done = end;
}

// Emit the code from the scan position to end as one token, and what
// was passed over before it as plain.
static void hltoken(Hl *x, i32 cls, iz end)
{
    assert(end >= x->i && end <= x->s.len);
    if (cls!=HL_PLAIN && end>x->i) {
        hlemit(x, x->i, HL_PLAIN);
        hlemit(x, end, cls);
    }
    x->i = end;
}

static u8 hlat(Str s, iz i)  // zero outside the string
{
    return i>=0 && i<s.len ? s.data[i] : 0;
}

static b32 hlin(u8 c, Str set)
{
    for (iz i = 0; i < set.len; i++) {
        if (c && c==set.data[i]) return 1;
    }
    return 0;
}

static b32 hlidchar(u8 c)
{
    return alnum(c) || c=='_' || c=='$' || c>=0x80;
}

static b32 hlidstart(u8 c)
{
    return letter(c) || c=='_' || c=='$' || c>=0x80;
}

static iz hlidend(Str s, iz i)
{
    for (; i<s.len && hlidchar(s.data[i]); i++) {}
    return i;
}

static iz hleol(Str s, iz i)
{
    for (; i<s.len && s.data[i]!='\n'; i++) {}
    return i;
}

static iz hlblank(Str s, iz i)  // skip spaces and tabs
{
    for (; i<s.len && (s.data[i]==' ' || s.data[i]=='\t'); i++) {}
    return i;
}

// End of a number: decimal, hex, floats with exponents, separators, and
// any alphanumeric suffix.
static iz hlnumber(Str s, iz i)
{
    b32 hex = s.data[i]=='0' && lowercase(hlat(s, i+1))=='x';
    iz  j   = i;
    for (; j < s.len; j++) {
        u8 c = s.data[j];
        if (alnum(c) || c=='_') {
            continue;
        } else if ((c=='.' || c=='\'') && alnum(hlat(s, j+1))) {
            continue;
        } else if (c=='.' && !hlidchar(hlat(s, j+1))) {
            continue;
        } else if ((c=='+' || c=='-') && j>i) {
            u8 e = lowercase(s.data[j-1]);
            if (hex ? e=='p' : e=='e') continue;
        }
        break;
    }
    return j;
}

static b32 hlmember(Str *w, iz n, Str s)
{
    for (iz lo = 0, hi = n; lo < hi;) {
        iz  mid = lo + (hi - lo)/2;
        i32 c   = compare(w[mid], s);
        if (!c) {
            return 1;
        } else if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return 0;
}

static Str hlkeywords[] = {
    "NULL", "_Alignas", "_Alignof", "_Atomic", "_Generic", "_Noreturn",
    "_Pragma", "_Static_assert", "_Thread_local", "__asm", "__asm__",
    "__attribute", "__attribute__", "__extension__", "__inline",
    "__inline__", "__restrict", "__thread", "__typeof", "__typeof__",
    "__volatile__", "alignas", "alignof", "asm", "auto", "break", "case",
    "catch", "class", "co_await", "co_return", "co_yield", "concept",
    "const", "const_cast", "consteval", "constexpr", "constinit",
    "continue", "decltype", "default", "delete", "do", "dynamic_cast",
    "else", "enum", "explicit", "export", "extern", "false", "for",
    "friend", "goto", "if", "inline", "mutable", "namespace", "new",
    "noexcept", "nullptr", "operator", "private", "protected", "public",
    "register", "reinterpret_cast", "requires", "restrict", "return",
    "sizeof", "static", "static_assert", "static_cast", "struct", "switch",
    "template", "this", "thread_local", "throw", "true", "try", "typedef",
    "typeid", "typename", "typeof", "typeof_unqual", "union", "using",
    "virtual", "volatile", "while",
};

static Str hlcxxonly[] = {  // of those, what are names to C
    "catch", "class", "co_await", "co_return", "co_yield", "concept",
    "const_cast", "consteval", "constinit", "decltype", "delete",
    "dynamic_cast", "explicit", "export", "friend", "mutable", "namespace",
    "new", "noexcept", "operator", "private", "protected", "public",
    "reinterpret_cast", "requires", "static_cast", "template", "this",
    "throw", "try", "typeid", "typename", "using", "virtual",
};

static Str hltypes[] = {
    "FILE", "_Bool", "_Complex", "_Float16", "b32", "b8", "bool", "byte",
    "c16", "c32", "c8", "char", "char16_t", "char32_t", "char8_t",
    "double", "f32", "f64", "float", "i16", "i32", "i64", "i8", "int",
    "isize", "iz", "jmp_buf", "long", "s16", "s8", "short", "signed",
    "u16", "u32", "u64", "u8", "unsigned", "uptr", "usize", "uz",
    "va_list", "void",
};

static Str hltdefs[]    = {"class", "enum", "struct", "typename", "union"};
static Str hlprefixes[] = {"L", "LR", "R", "U", "UR", "u", "u8", "u8R", "uR"};

// End of the string literal whose quote is at s[i], raw or not.
static iz hlstring(Str s, iz i, b32 raw)
{
    u8 q = s.data[i];
    if (raw && q=='"') {
        iz open = i + 1;
        for (; open<s.len && s.data[open]!='(' && s.data[open]!='\n'; open++) {}
        Str delim = span(s.data+i+1, s.data+open);
        for (iz j = open; j < s.len; j++) {
            if (s.data[j]==')' && startswith(cuthead(s, j+1), delim) &&
                    hlat(s, j+1+delim.len)=='"') {
                return j + 1 + delim.len + 1;
            }
        }
        return s.len;
    }
    for (iz j = i+1; j < s.len; j++) {
        u8 c = s.data[j];
        if (c == '\\') {
            j++;
        } else if (c == q) {
            return j + 1;
        } else if (c == '\n') {
            return j;
        }
    }
    return s.len;
}

// Capitalized with a lowercase letter, like Arena or Lisp_Object, but not
// a prefixed constant like SYS_write.
static b32 hlcamel(Str w)
{
    if (!w.len || w[0]<'A' || w[0]>'Z') {
        return 0;
    }
    iz  i     = 1;
    b32 lower = 0;
    for (; i<w.len && w[i]!='_'; i++) {
        lower |= w[i]>='a' && w[i]<='z';
    }
    if (!lower && i+1<w.len && w[i+1]>='a' && w[i+1]<='z') {
        return 0;
    }
    for (; i < w.len; i++) {
        lower |= w[i]>='a' && w[i]<='z';
    }
    return lower;
}

static Slice<HlTok> hlsource(Arena *perm, Str s, b32 cxx)
{
    Hl  x     = {perm, {}, s, 0, 0};
    b32 bol   = 1;         // nothing but whitespace so far on this line
    b32 pp    = 0;         // inside a preprocessor directive
    i32 depth = 0;         // brace depth
    i32 paren = 0;         // parenthesis depth
    b32 prev  = 0;         // last token was a name, or "name *"
    i32 next  = HL_PLAIN;  // class for a name after a tdef or #define
    Str known[32];         // type names declared so far
    i32 nknown = 0;

    while (x.i < s.len) {
        iz i = x.i;
        u8 c = s.data[i];
        if (c == '\n') {
            if (pp && hlat(s, i-1)!='\\') {
                pp   = 0;
                prev = 0;
            }
            bol  = 1;
            next = HL_PLAIN;
            prev &= !whitespace(hlat(s, i+1));  // "type\nname(" only unindented
            x.i++;
            continue;
        } else if (whitespace(c)) {
            x.i++;
            continue;
        }
        b32 first = bol;
        i32 want  = next;
        bol  = 0;
        next = HL_PLAIN;

        if (c=='/' && hlat(s, i+1)=='*') {
            iz end = find(cuthead(s, i+2), "*/");
            hltoken(&x, HL_COMMENT, end<0 ? s.len : i+2+end+2);
        } else if (c=='/' && hlat(s, i+1)=='/') {
            hltoken(&x, HL_COMMENT, hleol(s, i));
        } else if (c=='#' && first) {
            iz  beg = hlblank(s, i+1);
            iz  end = hlidend(s, beg);
            Str dir = span(s.data+beg, s.data+end);
            hltoken(&x, HL_PREPROC, end);
            pp   = 1;
            prev = 0;
            if (dir=="include" || dir=="include_next" || dir=="import") {
                iz j = hlblank(s, end);
                iz k = j;
                for (; k<s.len && s.data[k]!='>' && s.data[k]!='\n'; k++) {}
                if (hlat(s, j)=='<' && hlat(s, k)=='>') {
                    x.i = j;
                    hltoken(&x, HL_STRING, k+1);
                }
            } else if (dir == "define") {
                next = HL_FUNC;
            }
        } else if (c=='"' || c=='\'') {
            hltoken(&x, HL_STRING, hlstring(s, i, 0));
            prev = 0;
        } else if (digit(c) || (c=='.' && digit(hlat(s, i+1)))) {
            hltoken(&x, HL_NUMBER, hlnumber(s, i));
            prev = 0;
        } else if (hlidstart(c)) {
            iz  end  = hlidend(s, i);
            Str word = span(s.data+i, s.data+end);
            u8  q    = hlat(s, end);
            if ((q=='"' || q=='\'') && hlmember(hlprefixes, countof(hlprefixes), word)) {
                hltoken(&x, HL_STRING, hlstring(s, end, word[word.len-1]=='R'));
                prev = 0;
                continue;
            }
            b32 member  = (hlat(s, i-1)=='.' && hlat(s, i-2)!='.') ||
                          (hlat(s, i-1)=='>' && hlat(s, i-2)=='-');
            b32 keyword = !member && hlmember(hlkeywords, countof(hlkeywords), word) &&
                          (cxx || !hlmember(hlcxxonly, countof(hlcxxonly), word));
            iz  open    = hlblank(s, end);
            b32 call    = hlat(s, open) == '(';
            b32 isknown = 0;
            for (i32 k = 0; k<nknown && !isknown; k++) {
                isknown = known[k] == word;
            }
            i32 cls = HL_PLAIN;
            if (keyword) {
                cls  = HL_KEYWORD;
                next = hlmember(hltdefs, countof(hltdefs), word) ? (i32)HL_TYPE : next;
            } else if (want != HL_PLAIN) {
                cls = want;
                if (want==HL_TYPE && !isknown && nknown<countof(known)) {
                    known[nknown++] = word;
                }
            } else if (member) {
                // plain
            } else if (isknown || hlmember(hltypes, countof(hltypes), word)) {
                cls = HL_TYPE;
            } else if (word.len>2 && endswith(word, "_t")) {
                cls = HL_TYPE;
            } else if (!call && hlcamel(word)) {
                cls = HL_TYPE;
            }
            // "type name(" declares a function at file scope, but not
            // inside parentheses, nor when an expression follows
            u8  arg    = hlat(s, hlblank(s, open+1));
            b32 params = !digit(arg) && !hlin(arg, "&*!-\"'");
            if (cls==HL_PLAIN && call && prev && params && !depth && !paren && !pp) {
                cls = HL_FUNC;
            }
            hltoken(&x, cls, end);
            prev = !keyword;
        } else {
            if (!pp && c=='{') {
                depth++;
            } else if (!pp && c=='}') {
                depth -= depth > 0;
            } else if (!pp && c=='(') {
                paren++;
            } else if (!pp && c==')') {
                paren -= paren > 0;
            } else if (c==':' && hlat(s, i+1)==':') {
                x.i += 2;  // keep prev for Class::method(
                continue;
            }
            // Keep prev through a pointer declarator, and the end of
            // template arguments, but not multiplication or comparison
            b32 lspace = hlin(hlat(s, i-1), " \t");
            b32 rspace = hlin(hlat(s, i+1), " \t");
            b32 ptr    = (c=='*' || c=='&') && !(lspace && rspace);
            b32 targs  = c=='>' && !lspace && (rspace || hlat(s, i+1)=='>');
            prev = prev && (ptr || targs);
            x.i++;
        }
    }
    hlemit(&x, s.len, HL_PLAIN);
    return x.toks;
}

// Where in the source a try has its nth catch, from 0, by the brace that ends
// its block. -1 if the text doesn't go on with that many, as if a macro has it.
static iz hlcatch(Str s, Slice<HlTok> toks, iz at, i32 nth)
{
    if (hlat(s, at) != '}') {
        return -1;
    }
    iz k = 0;
    for (iz hi = toks.len; k < hi;) {
        iz mid = k + (hi - k)/2;
        if (toks[mid].end <= at) {
            k = mid + 1;
        } else {
            hi = mid;
        }
    }
    i32 deep = 1;
    for (iz i = at; i < s.len;) {
        for (; toks[k].end <= i; k++) {}
        HlTok t = toks[k];
        u8    c = s.data[i];
        if (t.cls==HL_COMMENT || t.cls==HL_STRING) {
            i = t.end;
        } else if (t.cls == HL_PREPROC) {
            for (; i<s.len && (s.data[i]!='\n' || s.data[i-1]=='\\'); i++) {}
        } else if (deep) {
            deep += c=='(' || c=='{' ? 1 : c==')' || c=='}' ? -1 : 0;
            i++;
        } else if (t.cls==HL_KEYWORD && startswith(cuthead(s, i), "catch")) {
            if (!nth--) {
                return i;
            }
            i = t.end;
        } else if (whitespace(c) || c=='(' || c=='{') {
            deep = !whitespace(c);
            i++;
        } else {
            return -1;
        }
    }
    return -1;
}

static Str hlcontrol[] = {
    "block", "br", "br_if", "br_on_cast", "br_on_cast_fail", "br_on_non_null",
    "br_on_null", "br_table", "call", "call_indirect", "call_ref", "catch",
    "catch_all", "delegate", "else", "end", "if", "loop", "rethrow",
    "return", "return_call", "return_call_indirect", "return_call_ref",
    "throw", "throw_ref", "try", "try_table", "unreachable",
};
static Str hlvaltypes[] = {
    "anyref", "arrayref", "eqref", "exnref", "externref", "f32", "f64", "func",
    "funcref", "i31ref", "i32", "i64", "import", "structref", "v128",
};

// The end of a name in Swashm's listing. It may be a C++ function's, with
// spaces and all, so it goes up to what may follow one.
static iz hlnameend(Str s, iz i)
{
    for (; i < s.len; i++) {
        Str rest = cuthead(s, i);
        if (startswith(rest, " (;") || startswith(rest, " (type ") || startswith(rest, " (param ") ||
                startswith(rest, " (result ")) {
            break;
        }
    }
    return i;
}

// A line of Swashm's listing: an instruction after its indent, or what a
// function or an import begins with.
static Slice<HlTok> hlinstr(Arena *perm, Str s)
{
    Hl  x    = {perm, {}, s, 0, 0};
    b32 op   = 1;  // no word came yet
    b32 flow = 0;  // the instruction is one of those
    while (x.i < s.len) {
        u8 c = s.data[x.i];
        if (c=='(' && hlat(s, x.i+1)==';') {
            iz end = find(cuthead(s, x.i+2), ";)");
            hltoken(&x, HL_COMMENT, end<0 ? s.len : x.i+2+end+2);
        } else if (c == '$') {
            hltoken(&x, flow ? HL_FUNC : HL_VAR, hlnameend(s, x.i));
        } else if (c == '"') {
            hltoken(&x, HL_STRING, hlstring(s, x.i, 0));
        } else if (digit(c) || (c=='-' && digit(hlat(s, x.i+1)))) {
            hltoken(&x, HL_NUMBER, hlnumber(s, x.i+(c=='-')));
        } else if (hlidstart(c)) {
            iz end = x.i;
            for (; end<s.len && (hlidchar(s.data[end]) || s.data[end]=='.'); end++) {}
            Str w  = span(s.data+x.i, s.data+end);
            b32 is = hlmember(hlvaltypes, countof(hlvaltypes), w);
            flow   = op ? w=="func" || hlmember(hlcontrol, countof(hlcontrol), w) : flow;
            hltoken(&x, op ? (flow ? HL_KEYWORD : HL_TYPE) : is ? HL_KEYWORD : HL_PLAIN, end);
            op = w == "import";
        } else {
            x.i++;
        }
    }
    hlemit(&x, s.len, HL_PLAIN);
    return x.toks;
}
