/*
 * RBASIC - Copyright (c) 2026 Ronald Hudson - SPDX-License-Identifier: GPL-3.0-or-later
 *
 * RBASIC - a structured BASIC interpreter for Linux, written in C.
 *
 * Build:  cc -O2 -o rbasic rbasic.c -lm
 * Usage:  rbasic program.bas [args...]
 *
 * Supported
 *   Types      INTEGER(%) LONG(&) SINGLE(!) DOUBLE(#) STRING($),
 *              DEFINT/DEFLNG/
 *              DEFSNG/DEFDBL/DEFSTR, DIM x AS type, CONST, DIM SHARED
 *   Control    IF/THEN/ELSE (one-line and block, ELSEIF), FOR/NEXT/STEP,
 *              WHILE/WEND, DO/LOOP [WHILE|UNTIL], SELECT CASE (value, a TO b,
 *              IS op x, ELSE), GOTO, GOSUB/RETURN, ON n GOTO/GOSUB, labels and
 *              line numbers, EXIT FOR/DO/SUB/FUNCTION, END, STOP, SYSTEM
 *   Procedures SUB/FUNCTION (recursion, by-reference args, array args),
 *              CALL, DECLARE (ignored), SHARED
 *   Data       arrays (multi-dim, OPTION BASE, REDIM, LBOUND/UBOUND),
 *              DATA/READ/RESTORE, SWAP, MID$ statement
 *   I/O        PRINT [USING], TAB, SPC, INPUT, LINE INPUT,
 *              INKEY$, CLS, LOCATE,
 *              COLOR (ANSI), SLEEP, BEEP, SHELL, sequential files:
 *              OPEN/CLOSE/PRINT #/INPUT #/LINE INPUT #/WRITE #/EOF/FREEFILE/KILL
 *   Functions  the usual numeric and string set (see the K_ABS.. list below)
 *
 * Not supported: graphics and sound, TYPE records, random/binary files,
 *                ON ERROR, DEF FN, CHAIN, COMMON.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <time.h>
#include <stdarg.h>
#include <unistd.h>
#include <termios.h>
#include <sys/select.h>
#include <sys/time.h>

/* ------------------------------------------------------------------ */
/* basic types                                                         */
/* ------------------------------------------------------------------ */
enum { TY_INT, TY_LNG, TY_SNG, TY_DBL, TY_STR };
typedef struct { int ty; double n; char *s; } Val;

#define KWS \
 X(PRINT,"PRINT") X(INPUT,"INPUT") X(LINE,"LINE") X(LET,"LET") X(IF,"IF") X(THEN,"THEN") \
 X(ELSE,"ELSE") X(ELSEIF,"ELSEIF") X(END,"END") X(FOR,"FOR") X(TO,"TO") X(STEP,"STEP") \
 X(NEXT,"NEXT") X(WHILE,"WHILE") X(WEND,"WEND") X(DO,"DO") X(LOOP,"LOOP") X(UNTIL,"UNTIL") \
 X(SELECT,"SELECT") X(CASE,"CASE") X(IS,"IS") X(GOTO,"GOTO") X(GOSUB,"GOSUB") \
 X(RETURN,"RETURN") X(SUB,"SUB") X(FUNCTION,"FUNCTION") X(CALL,"CALL") X(DECLARE,"DECLARE") \
 X(DIM,"DIM") X(REDIM,"REDIM") X(SHARED,"SHARED") X(CONST,"CONST") X(DATA,"DATA") \
 X(READ,"READ") X(RESTORE,"RESTORE") X(STOP,"STOP") X(SYSTEM,"SYSTEM") X(CLS,"CLS") \
 X(LOCATE,"LOCATE") X(COLOR,"COLOR") X(SWAP,"SWAP") X(RANDOMIZE,"RANDOMIZE") X(EXIT,"EXIT") \
 X(OPEN,"OPEN") X(CLOSE,"CLOSE") X(WRITE,"WRITE") X(AS,"AS") X(OUTPUT,"OUTPUT") \
 X(APPEND,"APPEND") X(USING,"USING") X(TAB,"TAB") X(SPC,"SPC") X(SLEEP,"SLEEP") \
 X(BEEP,"BEEP") X(OPTION,"OPTION") X(BASE,"BASE") X(DEFINT,"DEFINT") X(DEFLNG,"DEFLNG") \
 X(DEFSNG,"DEFSNG") X(DEFDBL,"DEFDBL") X(DEFSTR,"DEFSTR") X(INTEGER,"INTEGER") \
 X(LONG,"LONG") X(SINGLE,"SINGLE") X(DOUBLE,"DOUBLE") X(STRING,"STRING") X(AND,"AND") \
 X(OR,"OR") X(XOR,"XOR") X(NOT,"NOT") X(EQV,"EQV") X(IMP,"IMP") X(MOD,"MOD") \
 X(SCREEN,"SCREEN") X(WIDTH,"WIDTH") X(KILL,"KILL") X(SHELL,"SHELL") X(STATIC,"STATIC") \
 X(BYVAL,"BYVAL") X(REM,"REM") X(ON,"ON") X(ERROR,"ERROR") \
 /* ---- functions: everything from K_ABS on is a built-in function ---- */ \
 X(ABS,"ABS") X(ATN,"ATN") X(COS,"COS") X(SIN,"SIN") X(TAN,"TAN") X(EXP,"EXP") X(LOG,"LOG") \
 X(SQR,"SQR") X(SGN,"SGN") X(INT,"INT") X(FIX,"FIX") X(CINT,"CINT") X(CLNG,"CLNG") \
 X(CSNG,"CSNG") X(CDBL,"CDBL") X(RND,"RND") X(TIMER,"TIMER") X(LEN,"LEN") X(LEFTS,"LEFT$") \
 X(RIGHTS,"RIGHT$") X(MIDS,"MID$") X(INSTR,"INSTR") X(UCASES,"UCASE$") X(LCASES,"LCASE$") \
 X(LTRIMS,"LTRIM$") X(RTRIMS,"RTRIM$") X(STRS,"STR$") X(VAL,"VAL") X(CHRS,"CHR$") \
 X(ASC,"ASC") X(SPACES,"SPACE$") X(STRINGS,"STRING$") X(HEXS,"HEX$") X(OCTS,"OCT$") \
 X(INKEYS,"INKEY$") X(DATES,"DATE$") X(TIMES,"TIME$") X(EOF,"EOF") X(FREEFILE,"FREEFILE") \
 X(POS,"POS") X(LBOUND,"LBOUND") X(UBOUND,"UBOUND") X(COMMANDS,"COMMAND$")

enum {
#define X(a,b) K_##a,
KWS
#undef X
    NKW,
    S_LET = NKW, S_ENDIF, S_ENDSEL, S_ENDPROC, S_EXITFOR, S_EXITDO, S_EXITPROC, S_CASEELSE, S_NOP
};
static const char *kwname[] = {
#define X(a,b) b,
KWS
#undef X
};

enum { T_NUM, T_STR, T_ID, T_OP, T_COLON, T_NL };
enum { OP_LE = 256, OP_GE, OP_NE };

typedef struct { unsigned char type, nty; int sym; double num; char *str; } Tok;

/* ------------------------------------------------------------------ */
/* utilities                                                           */
/* ------------------------------------------------------------------ */
static int cur_line = 0;
static void rawoff(void);

static void *xmalloc(size_t n) { void *p = malloc(n ? n : 1); if (!p) { fputs("RBASIC: out of memory\n", stderr); exit(1); } return p; }
static void *xrealloc(void *q, size_t n) { void *p = realloc(q, n ? n : 1); if (!p) { fputs("RBASIC: out of memory\n", stderr); exit(1); } return p; }
static char *xstrdup(const char *s) { size_t n = strlen(s); char *p = xmalloc(n + 1); memcpy(p, s, n + 1); return p; }
static char *xstrndup(const char *s, size_t n) { char *p = xmalloc(n + 1); memcpy(p, s, n); p[n] = 0; return p; }

static void die(const char *fmt, ...) {
    va_list ap;
    fflush(stdout);
    rawoff();
    fprintf(stderr, "\nRBASIC error: ");
    va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap);
    fprintf(stderr, " in line %d\n", cur_line);
    exit(1);
}
static void lerr(int line, const char *m) {
    fprintf(stderr, "RBASIC: %s in line %d\n", m, line);
    exit(1);
}

/* ------------------------------------------------------------------ */
/* symbols                                                             */
/* ------------------------------------------------------------------ */
typedef struct Proc Proc;
typedef struct { char *name; int label; Proc *proc; } Sym;
static Sym *syms; static int nsym, capsym;
static int *htab; static int hcap;
static int deftype[26];

static unsigned hashs(const char *s) { unsigned h = 2166136261u; while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; } return h; }
static int findsym(const char *s) {
    if (!htab) return -1;
    unsigned i = hashs(s) & (hcap - 1);
    while (htab[i] >= 0) {
        if (!strcmp(syms[htab[i]].name, s)) return htab[i];
        i = (i + 1) & (hcap - 1);
    }
    return -1;
}
static void rehash(int newcap) {
    free(htab);
    hcap = newcap;
    htab = xmalloc(sizeof(int) * hcap);
    for (int i = 0; i < hcap; i++) htab[i] = -1;
    for (int k = 0; k < nsym; k++) {
        unsigned i = hashs(syms[k].name) & (hcap - 1);
        while (htab[i] >= 0) i = (i + 1) & (hcap - 1);
        htab[i] = k;
    }
}
static int intern(const char *s) {
    int id = findsym(s);
    if (id >= 0) return id;
    if (nsym >= capsym) { capsym = capsym ? capsym * 2 : 512; syms = xrealloc(syms, capsym * sizeof(Sym)); }
    if (!htab || (nsym + 1) * 2 >= hcap) rehash(hcap ? hcap * 2 : 1024);
    syms[nsym].name = xstrdup(s);
    syms[nsym].label = -1;
    syms[nsym].proc = NULL;
    id = nsym++;
    unsigned i = hashs(s) & (hcap - 1);
    while (htab[i] >= 0) i = (i + 1) & (hcap - 1);
    htab[i] = id;
    return id;
}
static int symty(int sym) {
    const char *n = syms[sym].name;
    switch (n[strlen(n) - 1]) {
    case '$': return TY_STR; case '%': return TY_INT; case '&': return TY_LNG;
    case '!': return TY_SNG; case '#': return TY_DBL;
    }
    int l = toupper((unsigned char)n[0]) - 'A';
    return (l >= 0 && l < 26) ? deftype[l] : TY_SNG;
}

/* ------------------------------------------------------------------ */
/* tokenizer                                                           */
/* ------------------------------------------------------------------ */
static Tok *toks; static int ntok, captok;

static void addt(int type, int sym, double num, int nty, char *str) {
    if (ntok >= captok) { captok = captok ? captok * 2 : 4096; toks = xrealloc(toks, captok * sizeof(Tok)); }
    toks[ntok].type = type; toks[ntok].nty = nty; toks[ntok].sym = sym;
    toks[ntok].num = num; toks[ntok].str = str;
    ntok++;
}

static void tokenize(const char *s, int line) {
    const char *p = s;
    int atstart = 1, first_tok = ntok;
    while (*p) {
        unsigned char c = *p;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { p++; continue; }
        if (c == '\'') break;
        if (c == '"') {
            const char *q = p + 1;
            while (*q && *q != '"') q++;
            addt(T_STR, 0, 0, 0, xstrndup(p + 1, q - p - 1));
            p = *q ? q + 1 : q; atstart = 0; continue;
        }
        if (isdigit(c) || (c == '.' && isdigit((unsigned char)p[1]))) {
            const char *q = p; char nb[96]; int n = 0, isf = 0, dexp = 0;
            while (isdigit((unsigned char)*q)) { if (n < 80) nb[n++] = *q; q++; }
            if (*q == '.') { isf = 1; nb[n++] = '.'; q++; while (isdigit((unsigned char)*q)) { if (n < 80) nb[n++] = *q; q++; } }
            if ((*q == 'e' || *q == 'E' || *q == 'd' || *q == 'D') &&
                (isdigit((unsigned char)q[1]) || ((q[1] == '+' || q[1] == '-') && isdigit((unsigned char)q[2])))) {
                isf = 1; dexp = (*q == 'd' || *q == 'D'); nb[n++] = 'e'; q++;
                if (*q == '+' || *q == '-') nb[n++] = *q++;
                while (isdigit((unsigned char)*q)) { if (n < 90) nb[n++] = *q; q++; }
            }
            nb[n] = 0;
            double v = strtod(nb, NULL); int ty;
            if (*q == '%') { ty = TY_INT; q++; }
            else if (*q == '&') { ty = TY_LNG; q++; }
            else if (*q == '!') { ty = TY_SNG; q++; }
            else if (*q == '#') { ty = TY_DBL; q++; }
            else if (dexp) ty = TY_DBL;
            else if (isf) {
                int dg = 0, lead = 1;
                for (char *r = nb; *r && *r != 'e'; r++) {
                    if (*r == '.') continue;
                    if (lead && *r == '0') continue;
                    lead = 0; dg++;
                }
                ty = dg > 7 ? TY_DBL : TY_SNG;
            } else ty = (v <= 32767) ? TY_INT : (v <= 2147483647.0 ? TY_LNG : TY_DBL);
            addt(T_NUM, 0, v, ty, NULL);
            p = q; atstart = (ntok - 1 == first_tok);   /* a leading line number keeps "start of statement" */
            continue;
        }
        if (c == '&' && (p[1] == 'H' || p[1] == 'h' || p[1] == 'O' || p[1] == 'o')) {
            int base = (p[1] == 'H' || p[1] == 'h') ? 16 : 8;
            const char *q = p + 2; double v = 0;
            while (isxdigit((unsigned char)*q) && (base == 16 || (*q >= '0' && *q <= '7'))) {
                v = v * base + (isdigit((unsigned char)*q) ? *q - '0' : toupper((unsigned char)*q) - 'A' + 10);
                q++;
            }
            int ty = TY_INT;
            if (*q == '&') { ty = TY_LNG; q++; }
            else if (v > 0xFFFF) ty = TY_LNG;
            if (ty == TY_INT && v > 32767) v -= 65536;
            else if (ty == TY_LNG && v > 2147483647.0) v -= 4294967296.0;
            addt(T_NUM, 0, v, ty, NULL);
            p = q; atstart = 0; continue;
        }
        if (isalpha(c)) {
            const char *q = p; char nm[300]; int n = 0;
            while (isalnum((unsigned char)*q) || *q == '_' || *q == '.') { if (n < 255) nm[n++] = toupper((unsigned char)*q); q++; }
            nm[n] = 0;
            if (*q == '$' || *q == '%' || *q == '&' || *q == '!' || *q == '#') {
                int absorb = 1;
                if (*q == '#') { int b = findsym(nm); if (b >= 0 && b < NKW) absorb = 0; }
                if (absorb) { nm[n++] = *q; nm[n] = 0; q++; }
            }
            int sym = intern(nm);
            if (sym == K_REM && atstart) break;
            addt(T_ID, sym, 0, 0, NULL);
            p = q;
            if (sym == K_DATA && atstart) {
                while (*p == ' ' || *p == '\t') p++;
                size_t len = strlen(p);
                while (len && (p[len - 1] == '\n' || p[len - 1] == '\r')) len--;
                addt(T_STR, 0, 0, 0, xstrndup(p, len));
                break;
            }
            atstart = (sym == K_THEN || sym == K_ELSE);
            continue;
        }
        p++;
        atstart = 0;
        switch (c) {
        case ':': addt(T_COLON, 0, 0, 0, NULL); atstart = 1; break;
        case '?': addt(T_ID, K_PRINT, 0, 0, NULL); break;
        case '<':
            if (*p == '=') { p++; addt(T_OP, OP_LE, 0, 0, NULL); }
            else if (*p == '>') { p++; addt(T_OP, OP_NE, 0, 0, NULL); }
            else addt(T_OP, '<', 0, 0, NULL);
            break;
        case '>':
            if (*p == '=') { p++; addt(T_OP, OP_GE, 0, 0, NULL); }
            else if (*p == '<') { p++; addt(T_OP, OP_NE, 0, 0, NULL); }
            else addt(T_OP, '>', 0, 0, NULL);
            break;
        case '=':
            if (*p == '<') { p++; addt(T_OP, OP_LE, 0, 0, NULL); }
            else if (*p == '>') { p++; addt(T_OP, OP_GE, 0, 0, NULL); }
            else addt(T_OP, '=', 0, 0, NULL);
            break;
        case '+': case '-': case '*': case '/': case '\\': case '^':
        case '(': case ')': case ',': case ';': case '#':
            addt(T_OP, c, 0, 0, NULL); break;
        default: {
            char m[48]; snprintf(m, sizeof m, "Illegal character '%c'", c);
            lerr(line, m);
        }
        }
    }
    addt(T_NL, 0, 0, 0, NULL);
}

/* ------------------------------------------------------------------ */
/* statements and loader                                               */
/* ------------------------------------------------------------------ */
typedef struct { int kind, line, t0, jump, aux; Val sel; } Stmt;
static Stmt *st; static int nst, capst;

static int emit(int kind, int line, int t0) {
    if (nst >= capst) { capst = capst ? capst * 2 : 1024; st = xrealloc(st, capst * sizeof(Stmt)); }
    memset(&st[nst], 0, sizeof(Stmt));
    st[nst].kind = kind; st[nst].line = line; st[nst].t0 = t0; st[nst].jump = -1; st[nst].aux = -1;
    return nst++;
}

typedef struct { int sym, ty, isarr; } Par;
struct Proc { int sym, isfunc, rtype, start, npar; Par par[24]; };

typedef struct { int kind, open, pend, chain, ncase; } Blk;
static Blk bs[512]; static int nb;
static int optbase = 0;

typedef struct { char *s; int quoted; } Datum;
static Datum *data; static int ndata, capdata;

static void blk_push(int kind, int open, int line) {
    if (nb >= 512) lerr(line, "Blocks nested too deeply");
    bs[nb].kind = kind; bs[nb].open = open; bs[nb].pend = -1; bs[nb].chain = -1; bs[nb].ncase = 0;
    nb++;
}
static void data_push(char *s, int q) {
    if (ndata >= capdata) { capdata = capdata ? capdata * 2 : 256; data = xrealloc(data, capdata * sizeof(Datum)); }
    data[ndata].s = s; data[ndata].quoted = q; ndata++;
}
static void add_data(const char *s) {
    const char *p = s;
    const char *t = s; while (*t == ' ' || *t == '\t') t++;
    if (!*t) return;
    for (;;) {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '"') {
            const char *a = ++p;
            while (*p && *p != '"') p++;
            data_push(xstrndup(a, p - a), 1);
            if (*p == '"') p++;
            while (*p && *p != ',') p++;
        } else {
            const char *a = p;
            while (*p && *p != ',') p++;
            const char *e = p;
            while (e > a && (e[-1] == ' ' || e[-1] == '\t')) e--;
            data_push(xstrndup(a, e - a), 0);
        }
        if (*p == ',') { p++; continue; }
        break;
    }
}

static void close_chain(Blk *b, int idx) {
    if (b->pend >= 0) st[b->pend].jump = idx;
    for (int e = b->chain; e >= 0;) { int nx = st[e].aux; st[e].jump = idx; e = nx; }
}
static void do_endif(int line) {
    if (nb == 0 || bs[nb - 1].kind != K_IF) lerr(line, "END IF without IF");
    int i = emit(S_ENDIF, line, 0);
    close_chain(&bs[nb - 1], i);
    nb--;
}
static void alt_branch(Blk *b, int line) {   /* emit the "skip to end" jump and patch previous false-target */
    int e = emit(K_ELSE, line, 0);
    st[e].aux = b->chain; b->chain = e;
    if (b->pend >= 0) { st[b->pend].jump = e; b->pend = -1; }
}

static int skip_stmt(int p, int lif) {
    for (;;) {
        Tok *t = &toks[p];
        if (t->type == T_NL || t->type == T_COLON) return p;
        if (lif > 0 && t->type == T_ID && t->sym == K_ELSE) return p;
        p++;
    }
}
static int find_then(int p, int line) {
    while (toks[p].type != T_NL && !(toks[p].type == T_ID && toks[p].sym == K_THEN)) p++;
    if (toks[p].type == T_NL) lerr(line, "IF without THEN");
    return p;
}
static int parse_type_tok(int p, int *ty) {  /* AS type  -> returns next token index */
    Tok *t = &toks[p];
    if (t->type != T_ID) return -1;
    switch (t->sym) {
    case K_INTEGER: *ty = TY_INT; break; case K_LONG: *ty = TY_LNG; break;
    case K_SINGLE: *ty = TY_SNG; break;  case K_DOUBLE: *ty = TY_DBL; break;
    case K_STRING: *ty = TY_STR; break;  default: return -1;
    }
    p++;
    if (toks[p].type == T_OP && toks[p].sym == '*') { p++; if (toks[p].type == T_NUM) p++; }
    return p;
}

static void load_proc_header(int p, int line, int isfunc, int idx) {
    p++;
    if (toks[p].type != T_ID || toks[p].sym < NKW) lerr(line, "Expected procedure name");
    int sym = toks[p].sym; p++;
    Proc *pr = xmalloc(sizeof(Proc)); memset(pr, 0, sizeof *pr);
    pr->sym = sym; pr->isfunc = isfunc; pr->rtype = -1; pr->start = idx + 1;
    if (syms[sym].proc) lerr(line, "Duplicate procedure definition");
    syms[sym].proc = pr;
    if (toks[p].type == T_OP && toks[p].sym == '(') {
        p++;
        while (!(toks[p].type == T_OP && toks[p].sym == ')')) {
            if (toks[p].type == T_ID && toks[p].sym == K_BYVAL) p++;
            if (toks[p].type != T_ID || toks[p].sym < NKW) lerr(line, "Bad parameter list");
            if (pr->npar >= 24) lerr(line, "Too many parameters");
            Par *pp = &pr->par[pr->npar++];
            pp->sym = toks[p].sym; pp->ty = -1; pp->isarr = 0; p++;
            if (toks[p].type == T_OP && toks[p].sym == '(') {
                p++; if (!(toks[p].type == T_OP && toks[p].sym == ')')) lerr(line, "Bad array parameter");
                p++; pp->isarr = 1;
            }
            if (toks[p].type == T_ID && toks[p].sym == K_AS) {
                int ty; int q = parse_type_tok(p + 1, &ty);
                if (q < 0) lerr(line, "Unsupported parameter type");
                pp->ty = ty; p = q;
            }
            if (toks[p].type == T_OP && toks[p].sym == ',') p++;
            else if (!(toks[p].type == T_OP && toks[p].sym == ')')) lerr(line, "Bad parameter list");
        }
        p++;
    }
    if (isfunc && toks[p].type == T_ID && toks[p].sym == K_AS) {
        int ty; int q = parse_type_tok(p + 1, &ty);
        if (q < 0) lerr(line, "Unsupported function type");
        pr->rtype = ty;
    }
}

static int load_stmt(int p, int line, int *lif) {
    Tok *T = &toks[p];
    int k = T->sym;
    if (T->type != T_ID) lerr(line, "Syntax error");
    switch (k) {
    case K_IF: {
        int th = find_then(p + 1, line);
        int i = emit(K_IF, line, p + 1);
        blk_push(K_IF, i, line); bs[nb - 1].pend = i;
        if (toks[th + 1].type == T_NL) return th + 1;
        (*lif)++;
        if (toks[th + 1].type == T_NUM) { emit(K_GOTO, line, th + 1); return th + 2; }
        return th + 1;
    }
    case K_ELSEIF: {
        if (nb == 0 || bs[nb - 1].kind != K_IF) lerr(line, "ELSEIF without IF");
        int th = find_then(p + 1, line);
        Blk *b = &bs[nb - 1];
        alt_branch(b, line);
        int i = emit(K_IF, line, p + 1);
        b->pend = i;
        return th + 1;
    }
    case K_ELSE: {
        if (nb == 0 || bs[nb - 1].kind != K_IF) lerr(line, "ELSE without IF");
        alt_branch(&bs[nb - 1], line);
        if (toks[p + 1].type == T_NUM) { emit(K_GOTO, line, p + 1); return p + 2; }
        return p + 1;
    }
    case K_END: {
        Tok *n = &toks[p + 1];
        if (n->type == T_ID && n->sym == K_IF) { do_endif(line); return p + 2; }
        if (n->type == T_ID && n->sym == K_SELECT) {
            if (nb == 0 || bs[nb - 1].kind != K_SELECT) lerr(line, "END SELECT without SELECT CASE");
            int i = emit(S_ENDSEL, line, 0);
            close_chain(&bs[nb - 1], i); nb--;
            return p + 2;
        }
        if (n->type == T_ID && (n->sym == K_SUB || n->sym == K_FUNCTION)) {
            if (nb == 0 || bs[nb - 1].kind != K_SUB) lerr(line, "END SUB without SUB");
            int i = emit(S_ENDPROC, line, 0);
            st[bs[nb - 1].open].jump = i; nb--;
            return p + 2;
        }
        emit(K_END, line, p + 1);
        return skip_stmt(p + 1, *lif);
    }
    case K_FOR: { int i = emit(K_FOR, line, p + 1); blk_push(K_FOR, i, line); return skip_stmt(p + 1, *lif); }
    case K_NEXT: {
        if (nb == 0 || bs[nb - 1].kind != K_FOR) lerr(line, "NEXT without FOR");
        int f = bs[nb - 1].open; int i = emit(K_NEXT, line, p + 1);
        st[i].jump = f; st[f].jump = i; nb--;
        return skip_stmt(p + 1, *lif);
    }
    case K_WHILE: { int i = emit(K_WHILE, line, p + 1); blk_push(K_WHILE, i, line); return skip_stmt(p + 1, *lif); }
    case K_WEND: {
        if (nb == 0 || bs[nb - 1].kind != K_WHILE) lerr(line, "WEND without WHILE");
        int f = bs[nb - 1].open; int i = emit(K_WEND, line, p + 1);
        st[i].jump = f; st[f].jump = i; nb--;
        return skip_stmt(p + 1, *lif);
    }
    case K_DO: { int i = emit(K_DO, line, p + 1); blk_push(K_DO, i, line); return skip_stmt(p + 1, *lif); }
    case K_LOOP: {
        if (nb == 0 || bs[nb - 1].kind != K_DO) lerr(line, "LOOP without DO");
        int f = bs[nb - 1].open; int i = emit(K_LOOP, line, p + 1);
        st[i].jump = f; st[f].jump = i; nb--;
        return skip_stmt(p + 1, *lif);
    }
    case K_SELECT: {
        if (!(toks[p + 1].type == T_ID && toks[p + 1].sym == K_CASE)) lerr(line, "Expected SELECT CASE");
        int i = emit(K_SELECT, line, p + 2); blk_push(K_SELECT, i, line);
        return skip_stmt(p + 2, *lif);
    }
    case K_CASE: {
        if (nb == 0 || bs[nb - 1].kind != K_SELECT) lerr(line, "CASE without SELECT CASE");
        Blk *b = &bs[nb - 1];
        if (b->ncase > 0) alt_branch(b, line);
        b->ncase++;
        if (toks[p + 1].type == T_ID && toks[p + 1].sym == K_ELSE) { emit(S_CASEELSE, line, 0); return p + 2; }
        int i = emit(K_CASE, line, p + 1);
        st[i].aux = b->open; b->pend = i;
        return skip_stmt(p + 1, *lif);
    }
    case K_SUB: case K_FUNCTION: {
        if (nb != 0) lerr(line, "SUB/FUNCTION cannot be nested");
        int i = emit(K_SUB, line, p + 1);
        load_proc_header(p, line, k == K_FUNCTION, i);
        blk_push(K_SUB, i, line);
        return skip_stmt(p + 1, *lif);
    }
    case K_EXIT: {
        Tok *n = &toks[p + 1];
        if (n->type == T_ID && (n->sym == K_FOR || n->sym == K_DO)) {
            int want = n->sym, o = -1;
            for (int i = nb - 1; i >= 0; i--) if (bs[i].kind == want) { o = bs[i].open; break; }
            if (o < 0) lerr(line, "EXIT outside of loop");
            int i = emit(want == K_FOR ? S_EXITFOR : S_EXITDO, line, 0);
            st[i].aux = o;
            return p + 2;
        }
        if (n->type == T_ID && (n->sym == K_SUB || n->sym == K_FUNCTION)) { emit(S_EXITPROC, line, 0); return p + 2; }
        lerr(line, "Syntax error");
        return p;
    }
    case K_DECLARE: return skip_stmt(p + 1, *lif);
    case K_DATA: {
        int i = emit(K_DATA, line, 0);
        st[i].aux = ndata;
        if (toks[p + 1].type == T_STR) add_data(toks[p + 1].str);
        return p + 2;
    }
    case K_DEFINT: case K_DEFLNG: case K_DEFSNG: case K_DEFDBL: case K_DEFSTR: {
        int ty = k == K_DEFINT ? TY_INT : k == K_DEFLNG ? TY_LNG : k == K_DEFSNG ? TY_SNG : k == K_DEFDBL ? TY_DBL : TY_STR;
        int q = p + 1;
        for (;;) {
            if (toks[q].type != T_ID) lerr(line, "Syntax error");
            const char *nm = syms[toks[q].sym].name;
            if (strlen(nm) != 1) lerr(line, "Syntax error");
            int a = toupper((unsigned char)nm[0]) - 'A', b = a; q++;
            if (toks[q].type == T_OP && toks[q].sym == '-') {
                q++;
                if (toks[q].type != T_ID) lerr(line, "Syntax error");
                nm = syms[toks[q].sym].name;
                if (strlen(nm) != 1) lerr(line, "Syntax error");
                b = toupper((unsigned char)nm[0]) - 'A'; q++;
            }
            if (a < 0 || b > 25 || a > b) lerr(line, "Syntax error");
            for (int c = a; c <= b; c++) deftype[c] = ty;
            if (toks[q].type == T_OP && toks[q].sym == ',') { q++; continue; }
            break;
        }
        return q;
    }
    case K_OPTION:
        if (toks[p + 1].type == T_ID && toks[p + 1].sym == K_BASE && toks[p + 2].type == T_NUM) {
            optbase = (int)toks[p + 2].num; return p + 3;
        }
        lerr(line, "Unsupported OPTION");
        return p;
    case K_PRINT: case K_INPUT: case K_LINE: case K_GOTO: case K_GOSUB: case K_RETURN: case K_CALL:
    case K_DIM: case K_REDIM: case K_SHARED: case K_CONST: case K_READ: case K_RESTORE: case K_STOP:
    case K_SYSTEM: case K_CLS: case K_LOCATE: case K_COLOR: case K_SWAP: case K_RANDOMIZE: case K_OPEN:
    case K_CLOSE: case K_WRITE: case K_SLEEP: case K_BEEP: case K_SCREEN: case K_WIDTH: case K_KILL:
    case K_SHELL: case K_MIDS: case K_ON:
        emit(k, line, p + 1);
        return skip_stmt(p + 1, *lif);
    case K_LET:
        emit(S_LET, line, p + 1);
        return skip_stmt(p + 1, *lif);
    default:
        if (k >= NKW) { emit(S_LET, line, p); return skip_stmt(p + 1, *lif); }
        lerr(line, "Syntax error");
    }
    return p;
}

static void load_line(int a, int line) {
    int p = a, lif = 0;
    if (toks[p].type == T_NUM) {
        char buf[32]; snprintf(buf, sizeof buf, "%ld", (long)toks[p].num);
        syms[intern(buf)].label = nst; p++;
    }
    for (;;) {
        Tok *T = &toks[p];
        if (T->type == T_NL) break;
        if (T->type == T_COLON) { p++; continue; }
        if (T->type == T_ID && T->sym >= NKW && toks[p + 1].type == T_COLON) {
            syms[T->sym].label = nst; p += 2; continue;
        }
        p = load_stmt(p, line, &lif);
    }
    while (lif-- > 0) do_endif(line);
}

/* ------------------------------------------------------------------ */
/* runtime state                                                       */
/* ------------------------------------------------------------------ */
typedef struct { int sym, ty, ndim, view, shared; int lo[8], hi[8]; long cnt; Val *d; } Var;
typedef struct Frame { Var **loc; Proc *proc; Var **own; int nown, cown; } Frame;
typedef struct { Var *ref, *tmpv; Val val; int byref, isarr; } Arg;
typedef struct { int idx; Val *cell; int ty; double limit, step; } FEnt;

static Var **globals;
static Frame *fr;
static int tp;                   /* token pointer used by the executor */
static int datap;
#define MAXFOR 4096
#define MAXGOSUB 4096
static FEnt fst[MAXFOR]; static int nfor, fbase;
static int gst[MAXGOSUB]; static int ngosub, gbase;

/* temp string pool */
static char **pool; static int npool, cpool;
static Val mkstr(const char *s) { Val v; v.ty = TY_STR; v.n = 0; v.s = (char *)s; return v; }
static Val tmpstr(char *m) {
    if (npool >= cpool) { cpool = cpool ? cpool * 2 : 256; pool = xrealloc(pool, cpool * sizeof *pool); }
    pool[npool++] = m;
    return mkstr(m);
}
static void poolrel(int mark) { while (npool > mark) free(pool[--npool]); }
static Val mknum(int ty, double x) { Val v; v.ty = ty; v.n = (ty == TY_SNG) ? (double)(float)x : x; v.s = NULL; return v; }

/* output */
static FILE *out; static int *ocol; static int scol; static int colored;
typedef struct { FILE *f; int col; } FileEnt;
static FileEnt files[256];

static void outc(int c) {
    fputc(c, out);
    if (c == '\n' || c == '\r') *ocol = 0;
    else if (c == '\t') *ocol = (*ocol / 8 + 1) * 8;
    else if ((c & 0xC0) != 0x80) (*ocol)++;
}
static void outs(const char *s) { while (*s) outc((unsigned char)*s++); }

/* terminal */
static struct termios orig_tio; static int rawmode;
static void rawon(void) {
    if (rawmode || !isatty(0)) return;
    tcgetattr(0, &orig_tio);
    struct termios t = orig_tio;
    t.c_lflag &= ~(ICANON | ECHO); t.c_cc[VMIN] = 0; t.c_cc[VTIME] = 0;
    tcsetattr(0, TCSANOW, &t);
    rawmode = 1;
}
static void rawoff(void) { if (rawmode) { tcsetattr(0, TCSANOW, &orig_tio); rawmode = 0; } }
static void cleanup(void) {
    fflush(stdout);
    for (int i = 0; i < 256; i++) if (files[i].f) fclose(files[i].f);
    rawoff();
    if (colored) { fputs("\033[0m", stdout); fflush(stdout); }
}

/* ------------------------------------------------------------------ */
/* variables                                                           */
/* ------------------------------------------------------------------ */
static void own_push(Var *v) {
    if (fr->nown >= fr->cown) { fr->cown = fr->cown ? fr->cown * 2 : 16; fr->own = xrealloc(fr->own, fr->cown * sizeof(Var *)); }
    fr->own[fr->nown++] = v;
}
static void freevar(Var *v) {
    if (!v->view) {
        if (v->ty == TY_STR) for (long i = 0; i < v->cnt; i++) free(v->d[i].s);
        free(v->d);
    }
    free(v);
}
static Var *makevar(int sym) {
    Var *v = xmalloc(sizeof *v); memset(v, 0, sizeof *v);
    v->sym = sym; v->ty = symty(sym); v->cnt = 1;
    v->d = xmalloc(sizeof(Val)); memset(v->d, 0, sizeof(Val));
    if (fr) own_push(v);
    return v;
}
static Var *getvar(int sym) {
    if (fr) {
        Var *v = fr->loc[sym];
        if (v) return v;
        v = globals[sym];
        if (v && v->shared) return v;
        v = makevar(sym); fr->loc[sym] = v;
        return v;
    }
    Var *v = globals[sym];
    if (!v) { v = makevar(sym); globals[sym] = v; }
    return v;
}
static double coerce(int ty, double x) {
    switch (ty) {
    case TY_INT: x = nearbyint(x); if (x > 32767 || x < -32768) die("Overflow"); return x;
    case TY_LNG: x = nearbyint(x); if (x > 2147483647.0 || x < -2147483648.0) die("Overflow"); return x;
    case TY_SNG: return (double)(float)x;
    }
    return x;
}
static void assign(Var *v, Val *e, Val x) {
    if (v->ty == TY_STR) {
        if (x.ty != TY_STR) die("Type mismatch");
        char *n = xstrdup(x.s); free(e->s); e->s = n;
    } else {
        if (x.ty == TY_STR) die("Type mismatch");
        e->n = coerce(v->ty, x.n);
    }
}
static Val getval(Var *v, Val *e) {
    if (v->ty == TY_STR) return mkstr(e->s ? e->s : "");
    return mknum(v->ty, e->n);
}
static void shape(Var *v, int nd, const int *lo, const int *hi) {
    long cnt = 1;
    for (int i = 0; i < nd; i++) {
        if (hi[i] < lo[i]) die("Subscript out of range");
        cnt *= (long)(hi[i] - lo[i] + 1);
        if (cnt > (1L << 27)) die("Out of memory");
    }
    if (!v->view) {
        if (v->ty == TY_STR) for (long i = 0; i < v->cnt; i++) free(v->d[i].s);
        free(v->d);
    }
    v->view = 0; v->ndim = nd; v->cnt = cnt;
    for (int i = 0; i < nd; i++) { v->lo[i] = lo[i]; v->hi[i] = hi[i]; }
    v->d = xmalloc(cnt * sizeof(Val)); memset(v->d, 0, cnt * sizeof(Val));
}
static Val *elem(Var *v, int n, const long *ix) {
    if (v->ndim == 0) {
        int lo[8], hi[8];
        for (int i = 0; i < n; i++) { lo[i] = optbase; hi[i] = 10; }
        shape(v, n, lo, hi);
    }
    if (v->ndim != n) die("Wrong number of dimensions");
    long off = 0;
    for (int i = 0; i < n; i++) {
        if (ix[i] < v->lo[i] || ix[i] > v->hi[i]) die("Subscript out of range");
        off = off * (v->hi[i] - v->lo[i] + 1) + (ix[i] - v->lo[i]);
    }
    return &v->d[off];
}

/* ------------------------------------------------------------------ */
/* number formatting                                                   */
/* ------------------------------------------------------------------ */
static void fmtflt(char *buf, double v, int prec, char ech) {
    if (v == 0) { strcpy(buf, "0"); return; }
    char t[64]; snprintf(t, sizeof t, "%.*e", prec - 1, v);
    char *e = strchr(t, 'e'); int ex = atoi(e + 1);
    if (ex < -3 || ex >= prec) {
        *e = 0;
        if (strchr(t, '.')) { char *q = t + strlen(t) - 1; while (*q == '0') *q-- = 0; if (*q == '.') *q = 0; }
        snprintf(buf, 64, "%s%c%c%02d", t, ech, ex < 0 ? '-' : '+', abs(ex));
    } else {
        int dec = prec - 1 - ex; if (dec < 0) dec = 0;
        snprintf(buf, 64, "%.*f", dec, v);
        if (strchr(buf, '.')) { char *q = buf + strlen(buf) - 1; while (*q == '0') *q-- = 0; if (*q == '.') *q = 0; }
        char *z = buf; if (*z == '-') z++;
        if (z[0] == '0' && z[1] == '.') memmove(z, z + 1, strlen(z));
    }
}
static void fmtnum(Val v, char *buf) {   /* buf >= 64 bytes */
    if (v.ty == TY_INT || v.ty == TY_LNG) { snprintf(buf, 64, "%ld", (long)v.n); return; }
    if (v.ty == TY_SNG) { fmtflt(buf, v.n, 7, 'E'); return; }
    for (int prec = 15; prec <= 17; prec++) {
        fmtflt(buf, v.n, prec, 'E');
        char t[64]; strcpy(t, buf);
        if (strtod(t, NULL) == v.n) break;
    }
    char *e = strchr(buf, 'E'); if (e) *e = 'D';
}

/* ------------------------------------------------------------------ */
/* expression parser                                                   */
/* ------------------------------------------------------------------ */
static int isop(int c) { return toks[tp].type == T_OP && toks[tp].sym == c; }
static int iskw(int k) { return toks[tp].type == T_ID && toks[tp].sym == k; }
static int atend(void) { int t = toks[tp].type; return t == T_COLON || t == T_NL || (t == T_ID && toks[tp].sym == K_ELSE); }
static void need_op(int c) { if (!isop(c)) die("Syntax error"); tp++; }

static Val expr(void);
static double N(Val v) { if (v.ty == TY_STR) die("Type mismatch"); return v.n; }
static long L(Val v) {
    double x = nearbyint(N(v));
    if (x > 2147483647.0 || x < -2147483648.0) die("Overflow");
    return (long)x;
}
static const char *S(Val v) { if (v.ty != TY_STR) die("Type mismatch"); return v.s; }

static Val *parse_elem(Var *v) {
    long ix[8]; int n = 0;
    need_op('(');
    for (;;) {
        if (n >= 8) die("Too many dimensions");
        ix[n++] = L(expr());
        if (isop(',')) { tp++; continue; }
        break;
    }
    need_op(')');
    return elem(v, n, ix);
}
static Val *lval(Var **pv) {
    Tok *t = &toks[tp];
    if (t->type != T_ID || t->sym < NKW) die("Syntax error");
    Var *v = getvar(t->sym); tp++; *pv = v;
    if (isop('(')) return parse_elem(v);
    if (v->ndim) die("Syntax error");
    return &v->d[0];
}
static int matchp(int i) {
    int d = 0;
    for (;; i++) {
        if (toks[i].type == T_NL) die("Missing )");
        if (toks[i].type == T_OP && toks[i].sym == '(') d++;
        else if (toks[i].type == T_OP && toks[i].sym == ')') { if (--d == 0) return i; }
    }
}

static int compare(Val a, Val b) {
    if (a.ty == TY_STR || b.ty == TY_STR) {
        if (a.ty != b.ty) die("Type mismatch");
        int c = strcmp(a.s, b.s); return c < 0 ? -1 : c > 0;
    }
    return a.n < b.n ? -1 : a.n > b.n;
}
static int cmp_test(int op, int c) {
    switch (op) {
    case '=': return c == 0; case '<': return c < 0; case '>': return c > 0;
    case OP_LE: return c <= 0; case OP_GE: return c >= 0; default: return c != 0;
    }
}
static int relop(void) {
    Tok *t = &toks[tp];
    if (t->type == T_OP && (t->sym == '=' || t->sym == '<' || t->sym == '>' || t->sym == OP_LE || t->sym == OP_GE || t->sym == OP_NE)) {
        tp++; return t->sym;
    }
    return 0;
}

static unsigned long long rng = 0x2545F4914F6CDD1DULL;
static double lastrnd = 0.5;
static double rnd01(void) {
    rng ^= rng >> 12; rng ^= rng << 25; rng ^= rng >> 27;
    lastrnd = (double)((rng * 2685821657736338717ULL) >> 11) / 9007199254740992.0;
    return lastrnd;
}

static Val call_user(Proc *pr);
static Val builtin(int k);

static Val e_primary(void) {
    Tok *t = &toks[tp];
    switch (t->type) {
    case T_NUM: tp++; return mknum(t->nty, t->num);
    case T_STR: tp++; return mkstr(t->str);
    case T_OP:
        if (t->sym == '(') { tp++; Val v = expr(); need_op(')'); return v; }
        die("Syntax error");
        break;
    case T_ID: {
        int sym = t->sym;
        if (sym >= K_ABS && sym < NKW) return builtin(sym);
        if (sym < NKW) die("Syntax error");
        Proc *pr = syms[sym].proc;
        if (pr && pr->isfunc) {
            int nextp = (toks[tp + 1].type == T_OP && toks[tp + 1].sym == '(');
            if (!(fr && fr->proc == pr && !nextp)) return call_user(pr);
        }
        Var *v = getvar(sym); tp++;
        if (isop('(')) { Val *e = parse_elem(v); return getval(v, e); }
        if (v->ndim) die("Syntax error");
        return getval(v, &v->d[0]);
    }
    default: break;
    }
    die("Syntax error");
    return mknum(TY_INT, 0);
}
static Val pow_operand(void) {
    if (isop('-')) { tp++; Val v = pow_operand(); return mknum(v.ty, -N(v)); }
    if (isop('+')) { tp++; return pow_operand(); }
    return e_primary();
}
static Val e_pow(void) {
    Val a = e_primary();
    while (isop('^')) {
        tp++;
        Val b = pow_operand();
        double x = N(a), y = N(b);
        int t = (a.ty == TY_DBL || b.ty == TY_DBL) ? TY_DBL : TY_SNG;
        double r = pow(x, y);
        if (isnan(r) || isinf(r)) die("Illegal function call");
        a = mknum(t, r);
    }
    return a;
}
static Val e_unary(void) {
    if (isop('-')) { tp++; Val v = e_unary(); return mknum(v.ty, -N(v)); }
    if (isop('+')) { tp++; return e_unary(); }
    return e_pow();
}
static Val e_mul(void) {
    Val a = e_unary();
    for (;;) {
        if (isop('*')) {
            tp++; Val b = e_unary();
            int t = a.ty > b.ty ? a.ty : b.ty; if (t < TY_LNG) t = TY_LNG;
            a = mknum(t, N(a) * N(b));
        } else if (isop('/')) {
            tp++; Val b = e_unary();
            double y = N(b); if (y == 0) die("Division by zero");
            int t = (a.ty == TY_DBL || b.ty == TY_DBL) ? TY_DBL : TY_SNG;
            a = mknum(t, N(a) / y);
        } else break;
    }
    return a;
}
static Val e_idiv(void) {
    Val a = e_mul();
    while (isop('\\')) {
        tp++; Val b = e_mul();
        long y = L(b); if (y == 0) die("Division by zero");
        a = mknum(TY_LNG, (double)(L(a) / y));
    }
    return a;
}
static Val e_mod(void) {
    Val a = e_idiv();
    while (iskw(K_MOD)) {
        tp++; Val b = e_idiv();
        long y = L(b); if (y == 0) die("Division by zero");
        a = mknum(TY_LNG, (double)(L(a) % y));
    }
    return a;
}
static Val e_add(void) {
    Val a = e_mod();
    for (;;) {
        if (isop('+')) {
            tp++; Val b = e_mod();
            if (a.ty == TY_STR || b.ty == TY_STR) {
                if (a.ty != b.ty) die("Type mismatch");
                size_t la = strlen(a.s), lb = strlen(b.s);
                char *m = xmalloc(la + lb + 1); memcpy(m, a.s, la); memcpy(m + la, b.s, lb + 1);
                a = tmpstr(m);
            } else {
                int t = a.ty > b.ty ? a.ty : b.ty; if (t < TY_LNG) t = TY_LNG;
                a = mknum(t, a.n + b.n);
            }
        } else if (isop('-')) {
            tp++; Val b = e_mod();
            int t = a.ty > b.ty ? a.ty : b.ty; if (t < TY_LNG) t = TY_LNG;
            a = mknum(t, N(a) - N(b));
        } else break;
    }
    return a;
}
static Val e_rel(void) {
    Val a = e_add();
    for (;;) {
        int op = relop();
        if (!op) break;
        Val b = e_add();
        a = mknum(TY_INT, cmp_test(op, compare(a, b)) ? -1 : 0);
    }
    return a;
}
static Val e_not(void) {
    if (iskw(K_NOT)) { tp++; Val v = e_not(); return mknum(TY_LNG, (double)(~L(v))); }
    return e_rel();
}
static Val e_logic(int lvl) {
    static const int kws[5] = { K_IMP, K_EQV, K_XOR, K_OR, K_AND };
    Val a = (lvl == 4) ? e_not() : e_logic(lvl + 1);
    while (iskw(kws[lvl])) {
        tp++;
        Val b = (lvl == 4) ? e_not() : e_logic(lvl + 1);
        long x = L(a), y = L(b), r;
        switch (lvl) {
        case 0: r = ~x | y; break; case 1: r = ~(x ^ y); break; case 2: r = x ^ y; break;
        case 3: r = x | y; break; default: r = x & y;
        }
        a = mknum(TY_LNG, (double)r);
    }
    return a;
}
static Val expr(void) { return e_logic(0); }

/* ------------------------------------------------------------------ */
/* built-in functions                                                  */
/* ------------------------------------------------------------------ */
static double parse_val(const char *s) {
    while (*s == ' ' || *s == '\t') s++;
    if (s[0] == '&' && (s[1] == 'H' || s[1] == 'h')) return (double)strtol(s + 2, NULL, 16);
    if (s[0] == '&' && (s[1] == 'O' || s[1] == 'o')) return (double)strtol(s + 2, NULL, 8);
    char b[128]; int n = 0; const char *p = s;
    if (*p == '+' || *p == '-') b[n++] = *p++;
    while (isdigit((unsigned char)*p) && n < 100) b[n++] = *p++;
    if (*p == '.') { b[n++] = *p++; while (isdigit((unsigned char)*p) && n < 100) b[n++] = *p++; }
    if ((*p == 'e' || *p == 'E' || *p == 'd' || *p == 'D') &&
        (isdigit((unsigned char)p[1]) || ((p[1] == '+' || p[1] == '-') && isdigit((unsigned char)p[2])))) {
        b[n++] = 'e'; p++;
        if (*p == '+' || *p == '-') b[n++] = *p++;
        while (isdigit((unsigned char)*p) && n < 120) b[n++] = *p++;
    }
    b[n] = 0;
    return strtod(b, NULL);
}
static int parse_number(const char *s, double *x) {
    const char *p = s;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) { *x = 0; return 1; }
    for (const char *q = p; *q; q++) if (!(isdigit((unsigned char)*q) || strchr("+-.eE ", *q))) return 0;
    char *e; *x = strtod(p, &e);
    while (*e == ' ') e++;
    return e != p && !*e;
}
static int inkey_raw(void) {
    fflush(stdout); rawon();
    unsigned char c;
    if (read(0, &c, 1) == 1) return c;
    return -1;
}
static Val inkey_val(void) {
    int c = inkey_raw();
    if (c < 0) { usleep(1000); return mkstr(""); }
    if (c == 27) {
        fd_set fs; struct timeval tv = { 0, 20000 };
        FD_ZERO(&fs); FD_SET(0, &fs);
        if (select(1, &fs, NULL, NULL, &tv) > 0) {
            unsigned char b1 = 0, b2 = 0;
            if (read(0, &b1, 1) == 1 && b1 == '[' && read(0, &b2, 1) == 1) {
                char key = 0;
                switch (b2) { case 'A': key = 'H'; break; case 'B': key = 'P'; break; case 'C': key = 'M'; break; case 'D': key = 'K'; break; }
                if (key) {
                    /* QBasic returns CHR$(0)+scancode; a C string can't hold a leading NUL,
                       so RBASIC returns CHR$(27)+scancode: Up=H Down=P Right=M Left=K */
                    char *r = xmalloc(3); r[0] = 0x1b; r[1] = key; r[2] = 0;
                    return tmpstr(r);
                }
            }
        }
        return mkstr("\x1b");
    }
    char *r = xmalloc(2); r[0] = (char)c; r[1] = 0;
    return tmpstr(r);
}
static FILE *getfile(long n) {
    if (n < 1 || n > 255 || !files[n].f) die("Bad file number");
    return files[n].f;
}
static char **cmdargs; static int ncmdargs;

static Val builtin(int k) {
    tp++;
    Val a[4]; int na = 0;
    if (k == K_LBOUND || k == K_UBOUND) {
        need_op('(');
        if (toks[tp].type != T_ID || toks[tp].sym < NKW) die("Syntax error");
        Var *v = getvar(toks[tp].sym); tp++;
        long d = 1;
        if (isop(',')) { tp++; d = L(expr()); }
        need_op(')');
        if (v->ndim == 0 || d < 1 || d > v->ndim) die("Subscript out of range");
        return mknum(TY_INT, k == K_LBOUND ? v->lo[d - 1] : v->hi[d - 1]);
    }
    if (isop('(')) {
        tp++;
        if (k == K_EOF && isop('#')) tp++;
        if (!isop(')')) {
            for (;;) {
                if (na >= 4) die("Syntax error");
                a[na++] = expr();
                if (isop(',')) { tp++; continue; }
                break;
            }
        }
        need_op(')');
    }
#define NEED(n) do { if (na < (n)) die("Illegal function call"); } while (0)
    switch (k) {
    case K_ABS: NEED(1); return mknum(a[0].ty, fabs(N(a[0])));
    case K_ATN: NEED(1); return mknum(a[0].ty == TY_DBL ? TY_DBL : TY_SNG, atan(N(a[0])));
    case K_COS: NEED(1); return mknum(a[0].ty == TY_DBL ? TY_DBL : TY_SNG, cos(N(a[0])));
    case K_SIN: NEED(1); return mknum(a[0].ty == TY_DBL ? TY_DBL : TY_SNG, sin(N(a[0])));
    case K_TAN: NEED(1); return mknum(a[0].ty == TY_DBL ? TY_DBL : TY_SNG, tan(N(a[0])));
    case K_EXP: NEED(1); return mknum(a[0].ty == TY_DBL ? TY_DBL : TY_SNG, exp(N(a[0])));
    case K_LOG: NEED(1); if (N(a[0]) <= 0) die("Illegal function call");
                return mknum(a[0].ty == TY_DBL ? TY_DBL : TY_SNG, log(N(a[0])));
    case K_SQR: NEED(1); if (N(a[0]) < 0) die("Illegal function call");
                return mknum(a[0].ty == TY_DBL ? TY_DBL : TY_SNG, sqrt(N(a[0])));
    case K_SGN: NEED(1); { double x = N(a[0]); return mknum(TY_INT, x > 0 ? 1 : x < 0 ? -1 : 0); }
    case K_INT: NEED(1); return mknum(a[0].ty, floor(N(a[0])));
    case K_FIX: NEED(1); return mknum(a[0].ty, trunc(N(a[0])));
    case K_CINT: NEED(1); return mknum(TY_INT, coerce(TY_INT, N(a[0])));
    case K_CLNG: NEED(1); return mknum(TY_LNG, coerce(TY_LNG, N(a[0])));
    case K_CSNG: NEED(1); return mknum(TY_SNG, N(a[0]));
    case K_CDBL: NEED(1); return mknum(TY_DBL, N(a[0]));
    case K_RND:
        if (na && N(a[0]) == 0) return mknum(TY_SNG, lastrnd);
        if (na && N(a[0]) < 0) { rng = (unsigned long long)(long long)(N(a[0]) * 1000003.0) * 2654435761ULL + 88172645463325252ULL; }
        return mknum(TY_SNG, rnd01());
    case K_TIMER: {
        struct timeval tv; gettimeofday(&tv, NULL);
        struct tm tmv; time_t tt = tv.tv_sec; localtime_r(&tt, &tmv);
        return mknum(TY_SNG, tmv.tm_hour * 3600.0 + tmv.tm_min * 60.0 + tmv.tm_sec + tv.tv_usec / 1e6);
    }
    case K_LEN: NEED(1); return mknum(TY_INT, (double)strlen(S(a[0])));
    case K_LEFTS: { NEED(2); const char *s = S(a[0]); long n = L(a[1]); if (n < 0) die("Illegal function call");
                    long len = (long)strlen(s); if (n > len) n = len; return tmpstr(xstrndup(s, n)); }
    case K_RIGHTS: { NEED(2); const char *s = S(a[0]); long n = L(a[1]); if (n < 0) die("Illegal function call");
                     long len = (long)strlen(s); if (n > len) n = len; return tmpstr(xstrndup(s + len - n, n)); }
    case K_MIDS: { NEED(2); const char *s = S(a[0]); long b = L(a[1]); long len = (long)strlen(s);
                   long n = na > 2 ? L(a[2]) : len;
                   if (b < 1 || n < 0) die("Illegal function call");
                   if (b > len) return mkstr("");
                   if (n > len - (b - 1)) n = len - (b - 1);
                   return tmpstr(xstrndup(s + b - 1, n)); }
    case K_INSTR: {
        NEED(2); long start = 1; const char *s, *t;
        if (na >= 3) { start = L(a[0]); s = S(a[1]); t = S(a[2]); } else { s = S(a[0]); t = S(a[1]); }
        if (start < 1) die("Illegal function call");
        long len = (long)strlen(s);
        if (start > len + 1) return mknum(TY_INT, 0);
        if (!*t) return mknum(TY_INT, (double)start);
        if (start > len) return mknum(TY_INT, 0);
        const char *f = strstr(s + start - 1, t);
        return mknum(TY_INT, f ? (double)(f - s + 1) : 0);
    }
    case K_UCASES: case K_LCASES: {
        NEED(1); char *m = xstrdup(S(a[0]));
        for (char *p = m; *p; p++) *p = (k == K_UCASES) ? toupper((unsigned char)*p) : tolower((unsigned char)*p);
        return tmpstr(m);
    }
    case K_LTRIMS: { NEED(1); const char *s = S(a[0]); while (*s == ' ') s++; return tmpstr(xstrdup(s)); }
    case K_RTRIMS: { NEED(1); const char *s = S(a[0]); size_t n = strlen(s); while (n && s[n - 1] == ' ') n--; return tmpstr(xstrndup(s, n)); }
    case K_STRS: {
        NEED(1); char b[80], c[96]; fmtnum(a[0], b);
        if (b[0] != '-') { c[0] = ' '; strcpy(c + 1, b); } else strcpy(c, b);
        return tmpstr(xstrdup(c));
    }
    case K_VAL: NEED(1); return mknum(TY_DBL, parse_val(S(a[0])));
    case K_CHRS: { NEED(1); long n = L(a[0]); if (n < 0 || n > 255) die("Illegal function call");
                   char *m = xmalloc(2); m[0] = (char)n; m[1] = 0; return tmpstr(m); }
    case K_ASC: { NEED(1); const char *s = S(a[0]); if (!*s) die("Illegal function call"); return mknum(TY_INT, (unsigned char)s[0]); }
    case K_SPACES: { NEED(1); long n = L(a[0]); if (n < 0) die("Illegal function call");
                     char *m = xmalloc(n + 1); memset(m, ' ', n); m[n] = 0; return tmpstr(m); }
    case K_STRINGS: {
        NEED(2); long n = L(a[0]); if (n < 0) die("Illegal function call");
        int ch = (a[1].ty == TY_STR) ? (unsigned char)(a[1].s[0]) : (int)L(a[1]);
        char *m = xmalloc(n + 1); memset(m, ch, n); m[n] = 0; return tmpstr(m);
    }
    case K_HEXS: { NEED(1); char b[40]; snprintf(b, sizeof b, "%lX", (unsigned long)(unsigned int)L(a[0])); return tmpstr(xstrdup(b)); }
    case K_OCTS: { NEED(1); char b[40]; snprintf(b, sizeof b, "%lo", (unsigned long)(unsigned int)L(a[0])); return tmpstr(xstrdup(b)); }
    case K_INKEYS: return inkey_val();
    case K_DATES: case K_TIMES: {
        char b[32]; time_t t = time(NULL); struct tm tmv; localtime_r(&t, &tmv);
        strftime(b, sizeof b, k == K_DATES ? "%m-%d-%Y" : "%H:%M:%S", &tmv);
        return tmpstr(xstrdup(b));
    }
    case K_EOF: { NEED(1); FILE *f = getfile(L(a[0])); int c = fgetc(f); if (c == EOF) return mknum(TY_INT, -1); ungetc(c, f); return mknum(TY_INT, 0); }
    case K_FREEFILE: for (int i = 1; i < 256; i++) if (!files[i].f) return mknum(TY_INT, i);
                     die("Too many files"); break;
    case K_POS: return mknum(TY_INT, scol + 1);
    case K_COMMANDS: {
        size_t n = 1; for (int i = 0; i < ncmdargs; i++) n += strlen(cmdargs[i]) + 1;
        char *m = xmalloc(n); m[0] = 0;
        for (int i = 0; i < ncmdargs; i++) { if (i) strcat(m, " "); strcat(m, cmdargs[i]); }
        return tmpstr(m);
    }
    }
    die("Unsupported function");
    return mknum(TY_INT, 0);
}

/* ------------------------------------------------------------------ */
/* procedure calls                                                     */
/* ------------------------------------------------------------------ */
static void run_from(int pc);

static int is_argend(int paren) { return paren ? (isop(',') || isop(')')) : (isop(',') || atend()); }

static int parse_args(Arg *a, int paren) {
    int n = 0;
    if (paren) { need_op('('); if (isop(')')) { tp++; return 0; } }
    else if (atend()) return 0;
    for (;;) {
        if (n >= 24) die("Too many arguments");
        Arg *x = &a[n++]; memset(x, 0, sizeof *x);
        Tok *t = &toks[tp]; int done = 0;
        if (t->type == T_ID && t->sym >= NKW && !(syms[t->sym].proc && syms[t->sym].proc->isfunc)) {
            int save = tp, sym = t->sym; tp++;
            if (is_argend(paren)) {
                Var *v = getvar(sym); x->ref = v; x->byref = 1; x->isarr = v->ndim > 0;
                if (!x->isarr) x->val = getval(v, &v->d[0]);
                done = 1;
            } else if (isop('(')) {
                Var *v = getvar(sym);
                if (toks[tp + 1].type == T_OP && toks[tp + 1].sym == ')') {
                    int sv = tp; tp += 2;
                    if (is_argend(paren)) { x->ref = v; x->byref = 1; x->isarr = 1; done = 1; } else tp = sv;
                } else {
                    int m = matchp(tp), sv = tp; tp = m + 1;
                    int ok = is_argend(paren); tp = sv;
                    if (ok && v->ndim > 0) {
                        Val *e = parse_elem(v);
                        Var *w = xmalloc(sizeof *w); memset(w, 0, sizeof *w);
                        w->ty = v->ty; w->cnt = 1; w->d = e; w->view = 1;
                        x->ref = w; x->tmpv = w; x->byref = 1; x->val = getval(v, e);
                        done = 1;
                    }
                }
            }
            if (!done) tp = save;
        }
        if (!done) x->val = expr();
        if (isop(',')) { tp++; continue; }
        break;
    }
    if (paren) need_op(')');
    return n;
}

static Val do_call(Proc *pr, Arg *a, int na) {
    if (na != pr->npar) die("Argument-count mismatch");
    Frame f; memset(&f, 0, sizeof f);
    f.loc = xmalloc(nsym * sizeof(Var *)); memset(f.loc, 0, nsym * sizeof(Var *));
    f.proc = pr;
    Frame *sfr = fr; int stp = tp;
    fr = &f;
    for (int i = 0; i < na; i++) {
        Par *pp = &pr->par[i];
        int pty = pp->ty >= 0 ? pp->ty : symty(pp->sym);
        Var *v;
        if (pp->isarr) { if (!a[i].isarr) die("Parameter type mismatch"); v = a[i].ref; }
        else if (a[i].isarr) die("Parameter type mismatch");
        else if (a[i].byref && a[i].ref->ty == pty) v = a[i].ref;
        else { v = makevar(pp->sym); v->ty = pty; assign(v, &v->d[0], a[i].val); }
        f.loc[pp->sym] = v;
    }
    Var *rv = NULL;
    if (pr->isfunc) {
        rv = makevar(pr->sym);
        rv->ty = pr->rtype >= 0 ? pr->rtype : symty(pr->sym);
        f.loc[pr->sym] = rv;
    }
    run_from(pr->start);
    Val res = mknum(TY_INT, 0); char *c = NULL;
    if (rv) {
        if (rv->ty == TY_STR) c = xstrdup(rv->d[0].s ? rv->d[0].s : "");
        else res = mknum(rv->ty, rv->d[0].n);
    }
    for (int i = 0; i < f.nown; i++) freevar(f.own[i]);
    free(f.own); free(f.loc);
    fr = sfr; tp = stp;
    for (int i = 0; i < na; i++) free(a[i].tmpv);
    if (c) res = tmpstr(c);
    return res;
}
static Val call_user(Proc *pr) {
    Arg a[24]; int na = 0;
    tp++;   /* name */
    if (isop('(')) na = parse_args(a, 1);
    return do_call(pr, a, na);
}

/* ------------------------------------------------------------------ */
/* PRINT helpers                                                       */
/* ------------------------------------------------------------------ */
static void printval(Val v) {
    if (v.ty == TY_STR) { outs(v.s); return; }
    char b[80]; fmtnum(v, b);
    if (b[0] != '-') outc(' ');
    outs(b); outc(' ');
}
static void zone(void) { int next = (*ocol / 14 + 1) * 14; while (*ocol < next) outc(' '); }
static void tabto(long n) { if (n < 1) n = 1; if (*ocol > n - 1) outc('\n'); while (*ocol < n - 1) outc(' '); }

static int numfield_start(const char *c) {
    if (*c == '#') return 1;
    if (*c == '.' && c[1] == '#') return 1;
    if (*c == '+' && (c[1] == '#' || c[1] == '.' || (c[1] == '$' && c[2] == '$') || (c[1] == '*' && c[2] == '*'))) return 1;
    if (c[0] == '$' && c[1] == '$') return 1;
    if (c[0] == '*' && c[1] == '*') return 1;
    return 0;
}
static const char *using_num(const char *f, double x) {
    int lead_plus = 0, dollar = 0, star = 0, trail = 0, nint = 0, ndec = 0, comma = 0, width = 0;
    if (*f == '+') { lead_plus = 1; f++; width++; }
    if (f[0] == '$' && f[1] == '$') { dollar = 1; f += 2; width += 2; nint++; }
    else if (f[0] == '*' && f[1] == '*') {
        star = 1; f += 2; width += 2; nint++;
        if (*f == '$') { dollar = 1; f++; width++; }
    }
    while (*f == '#' || *f == ',') { if (*f == '#') nint++; else comma = 1; width++; f++; }
    if (*f == '.' && f[1] == '#') { f++; width++; while (*f == '#') { ndec++; width++; f++; } }
    if (!lead_plus && (*f == '-' || *f == '+')) { trail = *f; f++; width++; }
    char dg[400]; snprintf(dg, sizeof dg, "%.*f", ndec, fabs(x));
    int neg = x < 0 && strtod(dg, NULL) != 0;
    char ip[400], body[420];
    char *dot = strchr(dg, '.');
    size_t il = dot ? (size_t)(dot - dg) : strlen(dg);
    int n = 0;
    for (size_t i = 0; i < il; i++) {
        if (comma && i > 0 && (il - i) % 3 == 0) ip[n++] = ',';
        ip[n++] = dg[i];
    }
    ip[n] = 0;
    if (nint == 0 && !strcmp(ip, "0")) ip[0] = 0;
    body[0] = 0;
    if (lead_plus) strcat(body, neg ? "-" : "+");
    else if (neg && !trail) strcat(body, "-");
    if (dollar) strcat(body, "$");
    strcat(body, ip);
    if (dot) strcat(body, dot);
    if (trail == '-') strcat(body, neg ? "-" : " ");
    else if (trail == '+') strcat(body, neg ? "-" : "+");
    int bl = (int)strlen(body);
    if (bl > width) { outc('%'); outs(body); }
    else { for (int i = bl; i < width; i++) outc(star ? '*' : ' '); outs(body); }
    return f;
}
static void do_using(void) {
    Val fv = expr(); const char *fm = S(fv);
    if (!isop(';') && !isop(',')) die("Syntax error");
    tp++;
    int stop = 0, nl = 1;
    do {
        const char *c = fm; int fields = 0;
        while (*c && !stop) {
            if (*c == '_' && c[1]) { outc(c[1]); c += 2; continue; }
            if (*c == '!' || *c == '&' || (*c == '\\' && strchr(c + 1, '\\')) || numfield_start(c)) {
                fields++;
                if (atend()) { stop = 1; break; }
                Val v = expr();
                if (isop(';') || isop(',')) { tp++; if (atend()) nl = 0; }
                if (*c == '!') { const char *s = S(v); outc(*s ? *s : ' '); c++; }
                else if (*c == '&') { outs(S(v)); c++; }
                else if (*c == '\\') {
                    const char *e = strchr(c + 1, '\\'); int w = (int)(e - c) + 1; const char *s = S(v);
                    for (int i = 0; i < w; i++) outc(i < (int)strlen(s) ? s[i] : ' ');
                    c = e + 1;
                } else c = using_num(c, N(v));
                continue;
            }
            outc(*c++);
        }
        if (fields == 0) break;
    } while (!stop && !atend());
    if (nl) outc('\n');
}

/* ------------------------------------------------------------------ */
/* INPUT helpers                                                       */
/* ------------------------------------------------------------------ */
static char *rd_line(FILE *f) {
    char *buf = NULL; size_t cap = 0;
    ssize_t n = getline(&buf, &cap, f);
    if (n < 0) { free(buf); die("Input past end of file"); }
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
    return buf;
}
static char *next_field(char **pc) {
    char *c = *pc; while (*c == ' ' || *c == '\t') c++;
    char *r;
    if (*c == '"') {
        char *a = ++c; while (*c && *c != '"') c++;
        r = xstrndup(a, c - a); if (*c) c++;
        while (*c && *c != ',') c++;
    } else {
        char *a = c; while (*c && *c != ',') c++;
        char *e = c; while (e > a && (e[-1] == ' ' || e[-1] == '\t')) e--;
        r = xstrndup(a, e - a);
    }
    if (*c == ',') c++;
    *pc = c;
    return r;
}
static char *read_field_file(FILE *f) {
    int c;
    do { c = fgetc(f); } while (c == ' ' || c == '\t' || c == '\n' || c == '\r');
    if (c == EOF) die("Input past end of file");
    size_t cap = 64, n = 0; char *b = xmalloc(cap);
    if (c == '"') {
        while ((c = fgetc(f)) != EOF && c != '"') { if (n + 1 >= cap) { cap *= 2; b = xrealloc(b, cap); } b[n++] = c; }
        while ((c = fgetc(f)) != EOF && c != ',' && c != '\n') ;
    } else {
        while (c != EOF && c != ',' && c != '\n') {
            if (c != '\r') { if (n + 1 >= cap) { cap *= 2; b = xrealloc(b, cap); } b[n++] = c; }
            c = fgetc(f);
        }
        while (n && b[n - 1] == ' ') n--;
    }
    b[n] = 0;
    return b;
}
static void do_input(int line_mode) {
    FILE *f = NULL;
    const char *prompt = NULL; int question = 1;
    if (isop('#')) { tp++; long n = L(expr()); need_op(','); f = getfile(n); }
    else if (toks[tp].type == T_STR) {
        prompt = toks[tp].str; tp++;
        if (isop(';')) tp++; else if (isop(',')) { tp++; question = 0; } else die("Syntax error");
        if (line_mode) question = 0;
    } else if (!line_mode) { /* plain INPUT x */ }
    if (!f) { fflush(stdout); rawoff(); }
    int tp0 = tp;
    for (;;) {
        tp = tp0;
        if (!f) {
            FILE *so = out; int *sc = ocol; out = stdout; ocol = &scol;
            if (prompt) outs(prompt);
            if (question && !line_mode) outs("? ");
            fflush(stdout);
            out = so; ocol = sc;
        }
        if (line_mode) {
            Var *v; Val *e = lval(&v);
            if (v->ty != TY_STR) die("Type mismatch");
            char *s = f ? rd_line(f) : rd_line(stdin);
            free(e->s); e->s = s;
            if (!f) scol = 0;
            return;
        }
        char *line = f ? NULL : rd_line(stdin), *cp = line;
        if (!f) scol = 0;
        int ok = 1;
        for (;;) {
            Var *v; Val *e = lval(&v);
            char *fld = f ? read_field_file(f) : next_field(&cp);
            if (v->ty == TY_STR) { free(e->s); e->s = fld; }
            else {
                double x;
                if (!parse_number(fld, &x)) ok = 0;
                else e->n = coerce(v->ty, x);
                free(fld);
                if (!ok) break;
            }
            if (isop(',')) { tp++; continue; }
            break;
        }
        free(line);
        if (ok) return;
        if (f) die("Type mismatch");
        puts("Redo from start");
    }
}

/* ------------------------------------------------------------------ */
/* misc statements                                                     */
/* ------------------------------------------------------------------ */
static int parse_type_rt(void) {
    int ty;
    int q = parse_type_tok(tp, &ty);
    if (q < 0) die("Unsupported type");
    tp = q;
    return ty;
}
static void do_dim(int redim) {
    int shared = 0;
    if (iskw(K_SHARED)) { shared = 1; tp++; }
    for (;;) {
        Tok *t = &toks[tp];
        if (t->type != T_ID || t->sym < NKW) die("Syntax error");
        int sym = t->sym; tp++;
        int nd = 0, lo[8], hi[8];
        if (isop('(')) {
            tp++;
            if (!isop(')')) for (;;) {
                if (nd >= 8) die("Too many dimensions");
                long a = L(expr());
                if (iskw(K_TO)) { tp++; long b = L(expr()); lo[nd] = (int)a; hi[nd] = (int)b; }
                else { lo[nd] = optbase; hi[nd] = (int)a; }
                nd++;
                if (isop(',')) { tp++; continue; }
                break;
            }
            need_op(')');
        }
        int ty = -1;
        if (iskw(K_AS)) { tp++; ty = parse_type_rt(); }
        Var **slot = fr ? &fr->loc[sym] : &globals[sym];
        Var *v = *slot;
        if (!v) { v = makevar(sym); *slot = v; }
        if (ty >= 0) v->ty = ty;
        if (shared && !fr) v->shared = 1;
        if (nd > 0) shape(v, nd, lo, hi);
        else if (v->ndim == 0) { if (v->ty == TY_STR) { free(v->d[0].s); v->d[0].s = NULL; } v->d[0].n = 0; }
        (void)redim;
        if (isop(',')) { tp++; continue; }
        break;
    }
}
static int target_label(void) {
    Tok *t = &toks[tp]; int sym = -1;
    if (t->type == T_ID) sym = t->sym;
    else if (t->type == T_NUM) { char b[32]; snprintf(b, sizeof b, "%ld", (long)t->num); sym = findsym(b); }
    else die("Syntax error");
    tp++;
    if (sym < 0 || syms[sym].label < 0) die("Label not defined");
    return syms[sym].label;
}
static void do_open(void) {
    Val fn = expr(); const char *name = S(fn);
    if (!iskw(K_FOR)) die("Syntax error");
    tp++;
    const char *mode;
    if (iskw(K_INPUT)) mode = "r"; else if (iskw(K_OUTPUT)) mode = "w"; else if (iskw(K_APPEND)) mode = "a";
    else die("Unsupported file mode");
    tp++;
    if (!iskw(K_AS)) die("Syntax error");
    tp++;
    if (isop('#')) tp++;
    long n = L(expr());
    if (n < 1 || n > 255) die("Bad file number");
    if (files[n].f) die("File already open");
    FILE *f = fopen(name, mode);
    if (!f) die("File not found");
    files[n].f = f; files[n].col = 0;
}
static void do_close(void) {
    if (atend()) { for (int i = 1; i < 256; i++) if (files[i].f) { fclose(files[i].f); files[i].f = NULL; } return; }
    for (;;) {
        if (isop('#')) tp++;
        long n = L(expr());
        if (n >= 1 && n < 256 && files[n].f) { fclose(files[n].f); files[n].f = NULL; }
        if (isop(',')) { tp++; continue; }
        break;
    }
}
static const int ansi_map[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };
static void do_color(void) {
    int fg = -1, bg = -1;
    if (!isop(',') && !atend()) fg = (int)L(expr());
    if (isop(',')) { tp++; if (!atend() && !isop(',')) bg = (int)L(expr()); }
    FILE *so = out; int *sc = ocol; out = stdout; ocol = &scol;
    if (fg >= 0) { int c = ansi_map[fg & 7]; fprintf(out, "\033[%dm", ((fg & 8) ? 90 : 30) + c); }
    if (bg >= 0) { int c = ansi_map[bg & 7]; fprintf(out, "\033[%dm", ((bg & 8) ? 100 : 40) + c); }
    colored = 1;
    out = so; ocol = sc;
}
static void do_locate(void) {
    long r = -1, c = -1;
    if (!isop(',') && !atend()) r = L(expr());
    if (isop(',')) { tp++; if (!isop(',') && !atend()) c = L(expr()); }
    while (!atend()) tp++;
    if (r >= 0 && c >= 0) printf("\033[%ld;%ldH", r, c);
    else if (r >= 0) printf("\033[%ldd", r);
    else if (c >= 0) printf("\033[%ldG", c);
    if (c >= 1) scol = (int)c - 1;
}

/* ------------------------------------------------------------------ */
/* executor                                                            */
/* ------------------------------------------------------------------ */
static void run_from(int pc) {
    int ofb = fbase, ogb = gbase;
    fbase = nfor; gbase = ngosub;
    for (;;) {
        Stmt *s = &st[pc];
        cur_line = s->line;
        int mark = npool;
        tp = s->t0;
        int npc = pc + 1;
        switch (s->kind) {
        case S_NOP: case S_ENDIF: case S_ENDSEL: case S_CASEELSE: case K_DATA: case K_SCREEN: case K_WIDTH:
            break;
        case K_END: case K_SYSTEM: case K_STOP:
            exit(0);
        case S_ENDPROC: case S_EXITPROC:
            poolrel(mark);
            nfor = fbase; ngosub = gbase; fbase = ofb; gbase = ogb;
            return;
        case K_SUB: npc = s->jump + 1; break;

        case K_IF: {
            Val c = expr();
            if (N(c) == 0) { npc = (st[s->jump].kind == K_ELSE) ? s->jump + 1 : s->jump; }
            break;
        }
        case K_ELSE: npc = s->jump; break;

        case K_FOR: {
            Var *v; Val *e = lval(&v);
            if (v->ty == TY_STR) die("Type mismatch");
            need_op('=');
            Val a = expr();
            if (!iskw(K_TO)) die("Syntax error");
            tp++;
            Val b = expr(); Val c = mknum(TY_INT, 1);
            if (iskw(K_STEP)) { tp++; c = expr(); }
            double lim = N(b), stp = N(c);
            e->n = coerce(v->ty, N(a));
            int pos = -1;
            for (int i = nfor - 1; i >= fbase; i--) if (fst[i].idx == pc) { pos = i; break; }
            if (pos < 0) { if (nfor >= MAXFOR) die("Out of memory"); pos = nfor; }
            nfor = pos + 1;
            fst[pos].idx = pc; fst[pos].cell = e; fst[pos].ty = v->ty; fst[pos].limit = lim; fst[pos].step = stp;
            if (stp >= 0 ? e->n > lim : e->n < lim) { nfor = pos; npc = s->jump + 1; }
            break;
        }
        case K_NEXT: {
            int pos = -1;
            for (int i = nfor - 1; i >= fbase; i--) if (fst[i].idx == s->jump) { pos = i; break; }
            if (pos < 0) die("NEXT without FOR");
            nfor = pos + 1;
            FEnt *f = &fst[pos];
            double nv = f->cell->n + f->step;
            if (f->ty == TY_SNG) nv = (double)(float)nv;
            f->cell->n = nv;
            if (f->step >= 0 ? nv <= f->limit : nv >= f->limit) npc = s->jump + 1;
            else nfor = pos;
            break;
        }
        case S_EXITFOR: {
            for (int i = nfor - 1; i >= fbase; i--) if (fst[i].idx == s->aux) { nfor = i; break; }
            npc = st[s->aux].jump + 1;
            break;
        }
        case K_WHILE: { Val c = expr(); if (N(c) == 0) npc = s->jump + 1; break; }
        case K_WEND: npc = s->jump; break;
        case K_DO:
            if (iskw(K_WHILE) || iskw(K_UNTIL)) {
                int until = iskw(K_UNTIL); tp++;
                int c = N(expr()) != 0;
                if (until ? c : !c) npc = s->jump + 1;
            }
            break;
        case K_LOOP:
            npc = s->jump;
            if (iskw(K_WHILE) || iskw(K_UNTIL)) {
                int until = iskw(K_UNTIL); tp++;
                int c = N(expr()) != 0;
                if (!(until ? !c : c)) npc = pc + 1;
            }
            break;
        case S_EXITDO: npc = st[s->aux].jump + 1; break;

        case K_SELECT: {
            Val v = expr();
            if (s->sel.ty == TY_STR) { free(s->sel.s); s->sel.s = NULL; }
            s->sel = v;
            if (v.ty == TY_STR) s->sel.s = xstrdup(v.s); else s->sel.s = NULL;
            break;
        }
        case K_CASE: {
            Val sv = st[s->aux].sel; int match = 0;
            for (;;) {
                if (iskw(K_IS)) { tp++; int op = relop(); if (!op) die("Syntax error"); Val b = expr(); match |= cmp_test(op, compare(sv, b)); }
                else {
                    Val a = expr();
                    if (iskw(K_TO)) { tp++; Val b = expr(); if (cmp_test(OP_GE, compare(sv, a)) && cmp_test(OP_LE, compare(sv, b))) match = 1; }
                    else match |= cmp_test('=', compare(sv, a));
                }
                if (isop(',')) { tp++; continue; }
                break;
            }
            if (!match) npc = (st[s->jump].kind == K_ELSE) ? s->jump + 1 : s->jump;
            break;
        }

        case K_GOTO: npc = target_label(); break;
        case K_GOSUB: {
            int t = target_label();
            if (ngosub >= MAXGOSUB) die("Out of stack space");
            gst[ngosub++] = pc + 1; npc = t;
            break;
        }
        case K_RETURN:
            if (ngosub <= gbase) die("RETURN without GOSUB");
            npc = gst[--ngosub];
            if (!atend()) npc = target_label();
            break;
        case K_ON: {
            if (toks[tp].type == T_ID && toks[tp].sym == K_ERROR) die("ON ERROR is not supported");
            long n = L(expr());
            int sub;
            if (iskw(K_GOTO)) sub = 0; else if (iskw(K_GOSUB)) sub = 1; else die("Syntax error");
            tp++;
            int i = 0, tgt = -1;
            for (;;) {
                int t = target_label();
                if (++i == n) tgt = t;
                if (isop(',')) { tp++; continue; }
                break;
            }
            if (tgt >= 0) {
                if (sub) { if (ngosub >= MAXGOSUB) die("Out of stack space"); gst[ngosub++] = pc + 1; }
                npc = tgt;
            }
            break;
        }

        case K_CALL: {
            if (toks[tp].type != T_ID || !syms[toks[tp].sym].proc) die("Subprogram not defined");
            Proc *pr = syms[toks[tp].sym].proc; tp++;
            Arg a[24]; int na = parse_args(a, isop('('));
            do_call(pr, a, na);
            break;
        }
        case S_LET: {
            Tok *t = &toks[tp];
            Proc *pr = (t->type == T_ID) ? syms[t->sym].proc : NULL;
            if (pr && !pr->isfunc) {
                tp++;
                int paren = 0;
                if (isop('(')) {
                    int m = matchp(tp); Tok *af = &toks[m + 1];
                    if (af->type == T_COLON || af->type == T_NL || (af->type == T_ID && af->sym == K_ELSE)) paren = 1;
                }
                Arg a[24]; int na = parse_args(a, paren);
                do_call(pr, a, na);
            } else {
                Var *v; Val *e = lval(&v);
                if (!isop('=')) die("Syntax error");
                tp++;
                Val x = expr();
                assign(v, e, x);
            }
            break;
        }
        case K_MIDS: {
            need_op('(');
            Var *v; Val *e = lval(&v);
            if (v->ty != TY_STR) die("Type mismatch");
            need_op(',');
            long start = L(expr()), len = -1;
            if (isop(',')) { tp++; len = L(expr()); }
            need_op(')'); need_op('=');
            Val x = expr(); const char *src = S(x);
            if (start < 1) die("Illegal function call");
            if (e->s) {
                long n = (long)strlen(e->s);
                if (start <= n) {
                    long cnt = n - (start - 1);
                    if (len >= 0 && len < cnt) cnt = len;
                    if ((long)strlen(src) < cnt) cnt = (long)strlen(src);
                    memcpy(e->s + start - 1, src, cnt);
                }
            }
            break;
        }
        case K_SWAP: {
            Var *va, *vb; Val *ea = lval(&va); need_op(','); Val *eb = lval(&vb);
            if ((va->ty == TY_STR) != (vb->ty == TY_STR)) die("Type mismatch");
            Val t = *ea; *ea = *eb; *eb = t;
            if (va->ty != TY_STR) { ea->n = coerce(va->ty, ea->n); eb->n = coerce(vb->ty, eb->n); }
            break;
        }
        case K_LET: break;
        case K_DIM: do_dim(0); break;
        case K_REDIM: do_dim(1); break;
        case K_SHARED: {
            if (!fr) break;
            for (;;) {
                Tok *t = &toks[tp];
                if (t->type != T_ID || t->sym < NKW) die("Syntax error");
                int sym = t->sym; tp++;
                if (isop('(')) { tp++; need_op(')'); }
                if (iskw(K_AS)) { tp++; parse_type_rt(); }
                if (!globals[sym]) { Frame *sv = fr; fr = NULL; globals[sym] = makevar(sym); fr = sv; }
                fr->loc[sym] = globals[sym];
                if (isop(',')) { tp++; continue; }
                break;
            }
            break;
        }
        case K_CONST:
            for (;;) {
                Tok *t = &toks[tp];
                if (t->type != T_ID || t->sym < NKW) die("Syntax error");
                int sym = t->sym; tp++;
                need_op('=');
                Val x = expr();
                Var *v = getvar(sym);
                const char *nm = syms[sym].name; char last = nm[strlen(nm) - 1];
                if (!strchr("$%&!#", last)) v->ty = x.ty;
                assign(v, &v->d[0], x);
                if (!fr) v->shared = 1;
                if (isop(',')) { tp++; continue; }
                break;
            }
            break;
        case K_READ:
            for (;;) {
                Var *v; Val *e = lval(&v);
                if (datap >= ndata) die("Out of DATA");
                Datum *d = &data[datap++];
                if (v->ty == TY_STR) { free(e->s); e->s = xstrdup(d->s); }
                else {
                    double x;
                    if (d->quoted || !parse_number(d->s, &x)) die("Type mismatch");
                    e->n = coerce(v->ty, x);
                }
                if (isop(',')) { tp++; continue; }
                break;
            }
            break;
        case K_RESTORE:
            if (atend()) datap = 0;
            else {
                int i = target_label();
                while (i < nst && st[i].kind != K_DATA) i++;
                datap = i < nst ? st[i].aux : ndata;
            }
            break;

        case K_PRINT: {
            FILE *so = out; int *sc = ocol;
            out = stdout; ocol = &scol;
            if (isop('#')) {
                tp++; long n = L(expr()); out = getfile(n); ocol = &files[n].col;
                if (isop(',')) tp++;
            }
            if (iskw(K_USING)) { tp++; do_using(); }
            else {
                int nl = 1;
                while (!atend()) {
                    if (isop(';')) { tp++; nl = 0; continue; }
                    if (isop(',')) { tp++; zone(); nl = 0; continue; }
                    if (iskw(K_TAB)) { tp++; need_op('('); long n = L(expr()); need_op(')'); tabto(n); nl = 1; continue; }
                    if (iskw(K_SPC)) { tp++; need_op('('); long n = L(expr()); need_op(')'); while (n-- > 0) outc(' '); nl = 1; continue; }
                    printval(expr()); nl = 1;
                }
                if (nl) outc('\n');
            }
            out = so; ocol = sc;
            break;
        }
        case K_WRITE: {
            FILE *so = out; int *sc = ocol;
            out = stdout; ocol = &scol;
            if (isop('#')) { tp++; long n = L(expr()); out = getfile(n); ocol = &files[n].col; if (isop(',')) tp++; }
            int first = 1;
            while (!atend()) {
                if (!first) outc(',');
                first = 0;
                Val v = expr();
                if (v.ty == TY_STR) { outc('"'); outs(v.s); outc('"'); }
                else { char b[80]; fmtnum(v, b); outs(b); }
                if (isop(',') || isop(';')) tp++;
            }
            outc('\n');
            out = so; ocol = sc;
            break;
        }
        case K_INPUT: do_input(0); break;
        case K_LINE:
            if (!iskw(K_INPUT)) die("Syntax error");
            tp++; do_input(1);
            break;
        case K_CLS: printf("\033[2J\033[H"); scol = 0; break;
        case K_LOCATE: do_locate(); break;
        case K_COLOR: do_color(); break;
        case K_BEEP: fputc('\a', stdout); fflush(stdout); break;
        case K_RANDOMIZE:
            if (atend()) rng ^= (unsigned long long)time(NULL) * 0x9E3779B97F4A7C15ULL;
            else rng = ((unsigned long long)(long long)(N(expr()) * 1000.0) + 1) * 0x9E3779B97F4A7C15ULL;
            if (!rng) rng = 1;
            break;
        case K_SLEEP:
            fflush(stdout);
            if (atend()) {
                rawoff(); rawon();
                fd_set fs; FD_ZERO(&fs); FD_SET(0, &fs);
                select(1, &fs, NULL, NULL, NULL);
                unsigned char c; if (read(0, &c, 1) < 0) {}
            } else {
                double secs = N(expr());
                if (secs > 0) usleep((useconds_t)(secs * 1e6));
            }
            break;
        case K_OPEN: do_open(); break;
        case K_CLOSE: do_close(); break;
        case K_KILL: { Val v = expr(); remove(S(v)); break; }
        case K_SHELL: { Val v = expr(); fflush(stdout); rawoff(); if (system(S(v))) {} break; }
        default:
            die("Unsupported statement");
        }
        poolrel(mark);
        pc = npc;
    }
}

/* ------------------------------------------------------------------ */
/* main                                                                */
/* ------------------------------------------------------------------ */
static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "RBASIC: cannot open %s\n", path); exit(1); }
    size_t cap = 65536, n = 0; char *b = xmalloc(cap);
    size_t r;
    while ((r = fread(b + n, 1, cap - n - 1, f)) > 0) { n += r; if (cap - n < 2) { cap *= 2; b = xrealloc(b, cap); } }
    b[n] = 0; fclose(f);
    return b;
}

int main(int argc, char **argv) {
    if (argc < 2 || !strcmp(argv[1], "-h") || !strcmp(argv[1], "--help")) {
        fprintf(stderr, "RBASIC - QBasic-style interpreter\nusage: %s program.bas [args...]\n", argv[0]);
        return argc < 2 ? 2 : 0;
    }
    cmdargs = argv + 2; ncmdargs = argc - 2;
    for (int i = 0; i < 26; i++) deftype[i] = TY_SNG;
    for (int i = 0; i < NKW; i++) { int id = intern(kwname[i]); if (id != i) { fputs("RBASIC: internal keyword table error\n", stderr); return 1; } }

    char *src = slurp(argv[1]);
    char *p = src;
    if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;
    int lineno = 0;
    if (p[0] == '#' && p[1] == '!') {              /* allow "#!/usr/local/bin/rbasic" scripts */
        while (*p && *p != '\n') p++;
        if (*p) p++;
        lineno++;
    }
    while (*p) {
        int start_line = lineno + 1;
        size_t cap = 256, len = 0; char *buf = xmalloc(cap);
        for (;;) {
            char *e = strchr(p, '\n');
            size_t n = e ? (size_t)(e - p) : strlen(p);
            lineno++;
            while (len + n + 2 >= cap) { cap *= 2; buf = xrealloc(buf, cap); }
            memcpy(buf + len, p, n); len += n; buf[len] = 0;
            p += n; if (*p == '\n') p++;
            size_t l2 = len; while (l2 && (buf[l2 - 1] == ' ' || buf[l2 - 1] == '\t' || buf[l2 - 1] == '\r')) l2--;
            if (l2 >= 2 && buf[l2 - 1] == '_' && (buf[l2 - 2] == ' ' || buf[l2 - 2] == '\t') && *p) { len = l2 - 1; buf[len] = 0; continue; }
            break;
        }
        int a = ntok;
        tokenize(buf, start_line);
        load_line(a, start_line);
        free(buf);
    }
    if (nb) lerr(st[bs[nb - 1].open].line, "Block not closed (missing END/NEXT/LOOP/WEND)");
    emit(K_END, lineno + 1, 0);

    globals = xmalloc(nsym * sizeof(Var *)); memset(globals, 0, nsym * sizeof(Var *));
    out = stdout; ocol = &scol;
    atexit(cleanup);
    run_from(0);
    return 0;
}
