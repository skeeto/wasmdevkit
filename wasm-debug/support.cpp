// support.cpp: what the engine needs of Prospero's other files
//
// This is free and unencumbered software released into the public domain.

// From edit.cpp

// Cut at most max bytes, backing up to a UTF-8 boundary.
static Str utf8head(Str s, iz max)
{
    if (s.len <= max) {
        return s;
    }
    iz n = max;
    for (; n>0 && (s[n]&0xc0)==0x80; n--) {}
    return takehead(s, n);
}

// From json.cpp

// Decode one code point at s[*i], strictly: overlong forms, values past
// U+10FFFF, and truncated sequences return -1, advancing past the
// longest valid prefix (at least one byte). Surrogates (WTF-8) decode
// as themselves for the caller to judge.
static i32 utf8strict(Str s, iz *i)
{
    u8 c = s[(*i)++];
    if (c < 0x80) {
        return c;
    }
    i32 n = c>=0xc2 && c<=0xdf ? 1 : c>=0xe0 && c<=0xef ? 2 :
            c>=0xf0 && c<=0xf4 ? 3 : 0;
    if (!n) {
        return -1;
    }
    u8  lo = c==0xe0 ? 0xa0 : c==0xf0 ? 0x90 : 0x80;
    u8  hi = c==0xf4 ? 0x8f : 0xbf;
    i32 r  = c & (0x3f >> n);
    for (i32 k = 0; k < n; k++) {
        if (*i == s.len) {
            return -1;
        }
        u8 b = s[*i];
        if (b<lo || b>hi) {
            return -1;
        }
        lo = 0x80;
        hi = 0xbf;
        r  = r<<6 | (b & 0x3f);
        (*i)++;
    }
    return r;
}

// Print a number by its digits, the first of them for 10^e10. Like
// JavaScript, plain notation from 1e-6 up to 1e21, else an exponent.
static void printdigits(Buf *b, u8 *digits, i32 n, i32 e10)
{
    if (e10<-6 || e10>20) {
        putbyte(b, digits[0]);
        if (n > 1) {
            putbyte(b, '.');
            print(b, Str{digits+1, n-1});
        }
        putbyte(b, 'e');
        print(b, (i64)e10);
    } else if (e10 < 0) {
        print(b, "0.");
        for (i32 i = -1; i > e10; i--) {
            putbyte(b, '0');
        }
        print(b, Str{digits, n});
    } else {
        for (i32 i = 0; i <= e10 || i < n; i++) {
            if (i == e10+1) {
                putbyte(b, '.');
            }
            putbyte(b, i<n ? digits[i] : '0');
        }
    }
}

// From tools.cpp

static Str basename(Str path)
{
    iz i = path.len;
    for (; i>0 && path[i-1]!='/' && path[i-1]!='\\'; i--) {}
    return cuthead(path, i);
}

// From guard.cpp

static b32 issep(u8 c, b32 win)
{
    return c=='/' || (win && c=='\\');
}

static b32 isdrive(Str p)  // "C:" and more
{
    return p.len>=2 && letter(p[0]) && p[1]==':';
}

// Length of the root of a path, 0 if relative: "/", "C:/", "//h/s/".
// On Windows, "\x" is rooted but has no root of its own: it takes the
// working directory's drive.
static iz pathroot(Str p, b32 win)
{
    if (!win) {
        return p.len && p[0]=='/';
    }
    if (p.len>=3 && isdrive(p) && issep(p[2], 1)) {
        return 3;
    }
    if (p.len>=2 && issep(p[0], 1) && issep(p[1], 1)) {
        iz i = 2;
        for (i32 parts = 0; parts < 2; parts++) {
            for (; i<p.len && !issep(p[i], 1); i++) {}
            i += i < p.len;
        }
        return i;
    }
    return 0;
}

// The Win32 form of an extended-length path: "\\?\C:\x" is "C:\x" and
// "\\?\UNC\h\s" is "\\h\s". Anything else after "\\?\" stays as it is.
// Repeated until nothing changes, so that the result never has another
// such prefix to strip.
static Str dosform(Arena *a, Str p)
{
    for (b32 own = 0;;) {
        if (p.len<4 || !issep(p[0], 1) || !issep(p[1], 1) || p[2]!='?' ||
                !issep(p[3], 1)) {
            return p;
        }
        Str rest = cuthead(p, 4);
        if (rest.len>=3 && isdrive(rest) && issep(rest[2], 1)) {
            p = rest;
        } else if (rest.len>=4 && equalfold(takehead(rest, 3), "UNC") &&
                   issep(rest[3], 1)) {
            // Copied once however many there are, "C/" becoming "//"
            p   = cuthead(own ? rest : clone(a, rest), 2);
            own = 1;
            p[0] = p[1] = '/';
        } else {
            return p;
        }
    }
}

// A path component as Win32 opens it: trailing dots and spaces dropped,
// except from "." and "..". The result may be empty.
static Str wincomp(Str c)
{
    if (c=="." || c=="..") {
        return c;
    }
    for (; c.len && (c[c.len-1]=='.' || c[c.len-1]==' '); c.len--) {}
    return c;
}

// Absolute, with "." and ".." folded and '/' separators. The working
// directory must be absolute. A ".." at the root stays at the root.
static Str normpath(Arena *a, Str cwd, Str path, b32 win)
{
    Str full = win ? dosform(a, path) : path;
    cwd = win ? dosform(a, cwd) : cwd;
    if (!pathroot(full, win)) {
        if (win && isdrive(full)) {
            // Drive-relative: the working directory if on that drive,
            // else the drive's root (other drives' directories are not
            // known here)
            Str rest  = cuthead(full, 2);
            iz  croot = pathroot(cwd, 1);
            if (croot==3 && equalfold(takehead(cwd, 2), takehead(full, 2))) {
                full = concat(a, concat(a, cwd, "/"), rest);
            } else {
                full = concat(a, concat(a, takehead(full, 2), "/"), rest);
            }
        } else if (win && full.len>=1 && issep(full[0], 1)) {
            // Rooted on the working directory's drive, if it has one: a
            // working directory from elsewhere (a log's) may not
            iz croot = pathroot(cwd, 1);
            full = croot ? concat(a, takehead(cwd, croot - 1), full) : full;
        } else {
            full = concat(a, concat(a, cwd, "/"), full);
        }
    }
    iz root = pathroot(full, win);

    Buf b(a, full.len + 2);
    for (iz i = 0; i < root; i++) {
        putbyte(&b, issep(full[i], win) ? '/' : full[i]);
    }
    if (win && root==3 && isdrive(full)) {
        b.data[0] = (u8)(full[0] & ~0x20);  // drive letters in upper case
    } else if (win && root>2 && b.data[root-1]!='/') {
        putbyte(&b, '/');  // "//h/s" as "//h/s/"
    }
    iz        broot = b.len;
    Slice<iz> kept  = {};  // length of b before each kept component
    for (iz i = root; i < full.len;) {
        iz j = i;
        for (; j<full.len && !issep(full[j], win); j++) {}
        Str comp = span(full.data+i, full.data+j);
        i = j + (j < full.len);
        if (win) {
            comp = wincomp(comp);
        }
        if (!comp.len || comp==".") {
            continue;
        } else if (comp == "..") {
            if (kept.len) {
                b.len = kept[kept.len-1];
                kept.len--;
            }
            continue;
        }
        kept = push(a, kept, b.len);
        if (b.len > broot) {
            putbyte(&b, '/');
        }
        print(&b, comp);
    }
    return finish(&b);
}

// A Windows path past its "\\?\" and "\\.\" prefixes, either separator,
// with *dot set if any was "\\.\".
static Str winunprefix(Str p, b32 *dot)
{
    *dot = 0;
    while (p.len>=4 && issep(p[0], 1) && issep(p[1], 1) && (p[2]=='?' || p[2]=='.') &&
           issep(p[3], 1)) {
        *dot |= p[2] == '.';
        p = cuthead(p, 4);
    }
    return p;
}

// Whether a path on a Windows host (win) may reach over the network: a
// UNC path, "\\h\s" or "\\?\UNC\h\s", but for WSL's own,
// "\\wsl.localhost\" and "\\wsl$\", and any prefixed path but a
// drive's, since the device namespace reaches the network too
// ("\\?\GLOBALROOT\Device\Mup\h\s"). Opening one may send the
// user's credentials (NTLM) to the host named. POSIX paths never are:
// network mounts look like any other folder.
static b32 netpath(Str path, b32 win)
{
    if (!win) {
        return 0;
    }
    b32 dot = 0;
    b32 nt  = path.len>=4 && issep(path[0], 1) && path[1]=='?' && path[2]=='?' &&
              issep(path[3], 1);
    Str p   = nt ? cuthead(path, 4) : winunprefix(path, &dot);
    if (p.len < path.len) {
        if (isdrive(p) && (p.len==2 || issep(p[2], 1))) {
            return 0;
        } else if (p.len<4 || !equalfold(takehead(p, 3), "UNC") || !issep(p[3], 1)) {
            return 1;
        }
        p = cuthead(p, 4);
    } else if (p.len>=2 && issep(p[0], 1) && issep(p[1], 1)) {
        p = cuthead(p, 2);
    } else {
        return 0;
    }
    iz i = 0;
    for (; i<p.len && !issep(p[i], 1); i++) {}
    Str host = takehead(p, i);
    return !equalfold(host, "wsl.localhost") && !equalfold(host, "wsl$");
}

// Not from there

static Str fromswashm(swashm_Str s)
{
    return {(u8 *)s.data, (iz)s.len};
}

static swashm_Str toswashm(Str s)
{
    return {s.data, s.len};
}

static char *cstr(Arena *a, Str s)
{
    char *r = alloc<char>(a, s.len+1);
    copybytes(r, s.data, s.len);
    return r;
}

static Str strof(char const *s)
{
    return {(u8 *)s, (iz)__builtin_strlen(s)};
}

// Like find, but in any case, and from a place on.
static iz findfold(Str s, Str needle, iz from = 0)
{
    for (iz i = from; i+needle.len <= s.len; i++) {
        if (equalfold(takehead(cuthead(s, i), needle.len), needle)) {
            return i;
        }
    }
    return -1;
}
