/*
 * dl.c - shared libraries loaded at run time (see ed_port.h): the 3D
 * libraries (OpenGL, PEX, PHIGS, IRIS GL), so that the program starts
 * on a machine that has none of them.  Built with ED_DL; without it the
 * call says no.
 *
 * HP-UX on PA-RISC, 32-bit: shl_load() (9.x and 10.20 have no
 * dlopen()).  Each library goes to the HEAD of the search order
 * (BIND_FIRST), as one that was linked before the X library: HP's
 * libX11 calls functions that PEX and libXhp11 define again
 * (_hppex_ctl_PreInitialize, at XOpenDisplay), and theirs must be the
 * ones found.  So a list names the libraries last-linked first, and is
 * loaded before the display is opened (ED_DL_EARLY).
 * Elsewhere dlopen(); on AIX a name like "libGL.a(shr.o)" is a member
 * of an archive.
 *
 * AIX 3.2 and 4.1 have no dlopen(), and their load() takes no member
 * of an archive.  But the system's loader loads the libraries that a
 * module names in its loader section.  So the program writes such a
 * module (XCOFF, some hundred bytes: no code, one pointer of data for
 * each function, each imported from its library), and load()s that:
 * the loader finds the libraries and fills in the pointers.  A name
 * that the first library does not have is asked of the next one.
 * (AIX 4.3 has dlopen(), but a program built on 4.1 runs there too.)
 *
 * A library is never unloaded: one that began to load others, or that
 * the X library knows by now, does not always come out whole.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "port/ed_port.h"

#define MAXNAME 256

/* the next name of a list entry ("a|b|c") into name; NULL at its end */
static const char *next_name(const char *p, char *name)
{
    const char *q;
    size_t len;

    if (*p == '\0')
        return NULL;
    q = strchr(p, '|');
    len = q != NULL ? (size_t)(q - p) : strlen(p);
    if (len >= MAXNAME)
        len = MAXNAME - 1;
    memcpy(name, p, len);
    name[len] = '\0';
    p += q != NULL ? (size_t)(q - p) : strlen(p);
    return *p == '|' ? p + 1 : p;
}

int ed_dl_there(const char *const *libs)
{
    char name[MAXNAME];
    const char *p;
    int i, any;

    for (i = 0; libs[i] != NULL; i++) {
        if (libs[i][0] == '?')
            continue;
        for (any = 0, p = libs[i]; !any &&
             (p = next_name(p, name)) != NULL; )
            any = name[0] != '/' || access(name, R_OK) == 0;
        if (!any)
            return 0;
    }
    return 1;
}

#ifndef ED_DL

int ed_dl_bind(const char *const *libs, const char *const *names,
               const size_t *offs, void *tab, char *why, size_t n)
{
    ED_UNUSED(libs);
    ED_UNUSED(names);
    ED_UNUSED(offs);
    ED_UNUSED(tab);
    ed_strlcpy(why, "built without run-time loading", n);
    return 0;
}

#elif defined(OC_AIX3) || (defined(OC_AIX4) && !defined(OC_AIX53))

#include <errno.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ldr.h>

#define MAXLIB   4              /* libraries of one call */
#define MAXPART  64             /* a library's file name, or member */
#define MAXMSG   500            /* loader messages read */
#define LIBPATH  "/usr/lib:/lib"
#define MODULE   "/tmp/.etchdown"       /* the module's file: + pid.n */
#define FILHSZ   20             /* XCOFF: the file header, */
#define AOUTSZ   72             /* the auxiliary header, */
#define SCNHSZ   40             /* a section header, */
#define LDHDRSZ  32             /* the loader section's header, */
#define LDSYMSZ  24             /* a symbol of it, */
#define LDRELSZ  12             /* a relocation of it */
#define NSCN     4              /* .text .data .bss .loader */

typedef struct {
    char dir[MAXNAME], base[MAXPART], mem[MAXPART];
    int  nsym;                  /* names asked of it */
    int  id;                    /* its import file ID, 0: not named */
} alib;

static unsigned char *put2(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)v;
    return p + 2;
}

static unsigned char *put4(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
    return p + 4;
}

static unsigned char *puts0(unsigned char *p, const char *s)
{
    size_t len = strlen(s) + 1;

    memcpy(p, s, len);
    return p + len;
}

static unsigned char *scnhdr(unsigned char *p, const char *name,
                             unsigned long addr, unsigned long size,
                             unsigned long ptr, unsigned long flags)
{
    memset(p, 0, SCNHSZ);
    strncpy((char *)p, name, 8);
    put4(p + 8, addr);          /* s_paddr */
    put4(p + 12, addr);         /* s_vaddr */
    put4(p + 16, size);
    put4(p + 20, ptr);          /* s_scnptr */
    put4(p + 36, flags);
    return p + SCNHSZ;
}

/* "dir/libGL.a(shr.o)" in parts */
static void lib_parts(const char *name, alib *l)
{
    const char *b = strrchr(name, '/'), *m;
    size_t len;

    l->dir[0] = l->mem[0] = '\0';
    if (b != NULL) {            /* (name is shorter than MAXNAME) */
        len = (size_t)(b - name);
        memcpy(l->dir, name, len);
        l->dir[len] = '\0';
        name = b + 1;
    }
    m = strchr(name, '(');
    len = m != NULL ? (size_t)(m - name) : strlen(name);
    if (len >= sizeof l->base)
        len = sizeof l->base - 1;
    memcpy(l->base, name, len);
    l->base[len] = '\0';
    if (m != NULL) {
        ed_strlcpy(l->mem, m + 1, sizeof l->mem);
        len = strlen(l->mem);
        if (len > 0 && l->mem[len - 1] == ')')
            l->mem[len - 1] = '\0';
    }
}

/* The module: names[i] (nn of them) imported from library lib[of[i]],
   its data one pointer for each, in that order.  Its size in *size;
   the caller frees it. */
static unsigned char *module(alib *lib, int nlib, const char *const *names,
                             const int *of, int nn, size_t *size)
{
    unsigned char *buf, *p, *st;
    size_t implen, stlen = 0, ldr, doff, dsize, len;
    int i, nid = 1;

    implen = sizeof LIBPATH + 2;
    for (i = 0; i < nlib; i++) {
        lib[i].id = 0;
        if (lib[i].nsym == 0)
            continue;
        lib[i].id = nid++;
        implen += strlen(lib[i].dir) + strlen(lib[i].base) +
                  strlen(lib[i].mem) + 3;
    }
    for (i = 0; i < nn; i++)
        if (strlen(names[i]) > 8)
            stlen += strlen(names[i]) + 3;
    ldr = LDHDRSZ + (size_t)nn * (LDSYMSZ + LDRELSZ) + implen + stlen;
    doff = FILHSZ + AOUTSZ + NSCN * SCNHSZ;     /* (a multiple of 4) */
    dsize = (size_t)nn * 4;
    *size = doff + dsize + ldr;
    buf = (unsigned char *)ed_malloc(*size);
    memset(buf, 0, *size);

    p = buf;                    /* the file header */
    p = put2(p, 0x01df);        /* U802TOCMAGIC */
    p = put2(p, NSCN);
    p += 12;                    /* no time, no symbol table */
    p = put2(p, AOUTSZ);
    p = put2(p, 0x3002);        /* F_SHROBJ | F_DYNLOAD | F_EXEC */
    p = put2(p, 0x010b);        /* the auxiliary header */
    p = put2(p, 1);
    p = put4(p, 0);             /* no text */
    p = put4(p, dsize);
    p = put4(p, 0);             /* no bss */
    p = put4(p, 0xffffffffUL);  /* no entry point */
    p += 12;                    /* text, data, TOC: at 0 */
    p = put2(p, 0);             /* o_snentry */
    p = put2(p, 1);             /* o_sntext */
    p = put2(p, 2);             /* o_sndata */
    p = put2(p, 1);             /* o_sntoc (as ld puts it) */
    p = put2(p, 4);             /* o_snloader */
    p = put2(p, 3);             /* o_snbss */
    p = put2(p, 2);             /* text and data aligned to 4 bytes */
    p = put2(p, 2);
    p[0] = 'R';                 /* o_modtype */
    p[1] = 'E';
    p = buf + FILHSZ + AOUTSZ;
    p = scnhdr(p, ".text", 0, 0, doff, 0x20);
    p = scnhdr(p, ".data", 0, dsize, doff, 0x40);
    p = scnhdr(p, ".bss", dsize, 0, 0, 0x80);
    p = scnhdr(p, ".loader", 0, ldr, doff + dsize, 0x1000);

    p = buf + doff + dsize;     /* the loader section */
    p = put4(p, 1);             /* l_version */
    p = put4(p, (unsigned long)nn);         /* symbols */
    p = put4(p, (unsigned long)nn);         /* relocations */
    p = put4(p, implen);
    p = put4(p, (unsigned long)nid);
    p = put4(p, LDHDRSZ + (size_t)nn * (LDSYMSZ + LDRELSZ));
    p = put4(p, stlen);
    p = put4(p, stlen > 0 ? ldr - stlen : 0);
    st = buf + *size - stlen;   /* the long names' strings */
    for (i = 0, len = 0; i < nn; i++) {
        if (strlen(names[i]) <= 8) {
            strncpy((char *)p, names[i], 8);
        } else {                /* l_zeroes 0, l_offset */
            put4(p + 4, len + 2);
            put2(st + len, strlen(names[i]) + 1);
            puts0(st + len + 2, names[i]);
            len += strlen(names[i]) + 3;
        }
        p[14] = 0x40;           /* l_smtype: L_IMPORT */
        p[15] = 0x0a;           /* l_smclas: XMC_DS, a function */
        put4(p + 16, (unsigned long)lib[of[i]].id);
        p += LDSYMSZ;
    }
    for (i = 0; i < nn; i++) {  /* data word i: symbol i's address */
        p = put4(p, (unsigned long)i * 4);
        p = put4(p, (unsigned long)i + 3);
        p = put2(p, 0x1f00);    /* 32 bits, R_POS */
        p = put2(p, 2);         /* in .data */
    }
    p = puts0(p, LIBPATH);      /* import file 0: where to look */
    p += 2;
    for (i = 0; i < nlib; i++)
        if (lib[i].id != 0) {
            p = puts0(p, lib[i].dir);
            p = puts0(p, lib[i].base);
            p = puts0(p, lib[i].mem);
        }
    return buf;
}

/* Write the module to a new file of the user's own (so the system
   keeps no shared copy of it) and load it: the address of its data,
   or NULL; *written says if the file could be written. */
static void *load_module(const unsigned char *buf, size_t size,
                         int *written)
{
    static int serial;
    int (*entry)();             /* (as AIX's load() says it) */
    char path[64];
    void *p = NULL;
    long w;
    int fd, k, e;

    *written = 0;
    for (k = 0; k < 4; k++) {
        ed_snprintf(path, sizeof path, "%s%ld.%d", MODULE,
                    (long)getpid(), serial++);
        fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0700);
        if (fd >= 0)
            break;
    }
    if (fd < 0)
        return NULL;
    w = (long)write(fd, (const char *)buf, size);
    e = errno;
    if (close(fd) != 0 || w != (long)size) {
        unlink(path);
        errno = w != (long)size ? e : errno;
        return NULL;
    }
    *written = 1;
    errno = 0;
    entry = load(path, L_NOAUTODEFER, NULL);
    e = errno;
    unlink(path);
    /* (with no entry point in the module: where its data is) */
    memcpy(&p, &entry, sizeof p);
    errno = e;
    return p;
}

/* Why the last load() failed, from the loader's messages: each is a
   number and words.  3 (AIX 3 and 4.1) or 36 (later), then a name: its
   library does not have it; it is asked of the next library (of[]).
   2 or 50, then a library and a member: that one is not there (the
   module itself is named so too).  1: names moved, try again; 0: no,
   and why says why. */
static int try_next(const char *const *names, int *of, int nn, int nlib,
                    char *why, size_t n)
{
    char *msg[MAXMSG + 1], *s, *sp;
    size_t len;
    int i, k, code, moved = 0;

    msg[0] = NULL;
    if (loadquery(L_GETMESSAGES, msg, sizeof msg - sizeof msg[0]) == -1)
        return 0;
    for (k = 0; k < MAXMSG && msg[k] != NULL; k++) {
        code = atoi(msg[k]);
        s = strchr(msg[k], ' ');
        if (s == NULL)
            continue;
        while (*s == ' ')
            s++;
        if ((code == 2 || code == 50) && strstr(s, MODULE) == NULL) {
            sp = strchr(s, ' ');
            if (sp != NULL)     /* "library member" */
                ed_snprintf(why, n, "%.*s(%s) is not there",
                            (int)(sp - s), s, sp + 1);
            else
                ed_snprintf(why, n, "%s is not there", s);
            return 0;
        }
        if (code != 3 && code != 36)
            continue;
        sp = strchr(s, ' ');
        len = sp != NULL ? (size_t)(sp - s) : strlen(s);
        for (i = 0; i < nn; i++)
            if (strlen(names[i]) == len && strncmp(names[i], s, len) == 0)
                break;
        if (i == nn)
            continue;
        if (of[i] + 1 >= nlib) {
            ed_snprintf(why, n, "no %s() in the library", names[i]);
            return 0;
        }
        of[i]++;
        moved = 1;
    }
    return moved;
}

int ed_dl_bind(const char *const *libs, const char *const *names,
               const size_t *offs, void *tab, char *why, size_t n)
{
    alib lib[MAXLIB];
    char name[MAXNAME];
    unsigned char *buf;
    void **data = NULL;
    size_t size;
    int *of, nlib = 0, nn = 0, i, k, e, written;

    if (getenv("ETCHDOWN_NODL") != NULL) {      /* (a test) */
        ed_strlcpy(why, "ETCHDOWN_NODL is set", n);
        return 0;
    }
    for (i = 0; libs[i] != NULL && nlib < MAXLIB; i++)
        if (next_name(libs[i] + (libs[i][0] == '?'), name) != NULL)
            lib_parts(name, &lib[nlib++]);
    while (names[nn] != NULL)
        nn++;
    if (nlib == 0 || nn == 0) {
        ed_strlcpy(why, "no library named", n);
        return 0;
    }
    of = (int *)ed_malloc((size_t)nn * sizeof *of);
    for (i = 0; i < nn; i++)
        of[i] = 0;              /* all asked of the first library */
    for (;;) {
        for (k = 0; k < nlib; k++)
            lib[k].nsym = 0;
        for (i = 0; i < nn; i++)
            lib[of[i]].nsym++;
        buf = module(lib, nlib, names, of, nn, &size);
        data = (void **)load_module(buf, size, &written);
        e = errno;
        ed_free(buf);
        if (data != NULL)
            break;
        if (!written) {
            ed_snprintf(why, n, "can't write %s*: %s", MODULE,
                        strerror(e));
            break;
        }
        ed_snprintf(why, n, "%s: %s", lib[0].base,
                    e != 0 ? strerror(e) : "can't load it");
        if (!try_next(names, of, nn, nlib, why, n))
            break;
    }
    if (data != NULL) {
        /* (a pointer of the function's own type is there) */
        for (i = 0; i < nn; i++)
            memcpy((char *)tab + offs[i], &data[i], sizeof data[i]);
        if (n > 0)
            why[0] = '\0';
    }
    ed_free(of);
    return data != NULL;
}

#else /* ED_DL */

#include <errno.h>

#define MAXLIB  8               /* libraries of one call */

#if defined(__hpux) && !defined(__LP64__) && !defined(__ia64)

#include <dl.h>

typedef shl_t lib_t;

static int lib_open(const char *name, lib_t *h, char *why, size_t n)
{
    errno = 0;
    *h = shl_load((char *)name, BIND_DEFERRED | BIND_FIRST, 0L);
    if (*h != NULL)
        return 1;
    ed_snprintf(why, n, "%s: %s", name,
                errno != 0 ? strerror(errno) : "can't load it");
    return 0;
}

static int lib_sym(lib_t h, const char *name, int data, void **p)
{
    *p = NULL;
    return shl_findsym(&h, (char *)name, data ? TYPE_DATA : TYPE_PROCEDURE,
                       (void *)p) == 0 && *p != NULL;
}

#else /* dlopen() */

#include <dlfcn.h>

#ifndef RTLD_GLOBAL
#define RTLD_GLOBAL 0
#endif

typedef void *lib_t;

static int lib_open(const char *name, lib_t *h, char *why, size_t n)
{
    const char *e;
    int mode = RTLD_LAZY | RTLD_GLOBAL;

#ifdef RTLD_MEMBER
    if (strchr(name, '(') != NULL)
        mode |= RTLD_MEMBER;
#endif
    *h = dlopen(name, mode);
    if (*h != NULL)
        return 1;
    e = dlerror();
    /* (most systems name the file in what they say) */
    if (e != NULL && strstr(e, name) != NULL)
        ed_strlcpy(why, e, n);
    else
        ed_snprintf(why, n, "%s: %s", name, e != NULL ? e : "can't load it");
    return 0;
}

static int lib_sym(lib_t h, const char *name, int data, void **p)
{
    ED_UNUSED(data);
    *p = dlsym(h, name);
    return *p != NULL;
}

#endif

/* One entry of the list: the first of its names that loads. */
static int open_any(const char *names, lib_t *h, char *why, size_t n)
{
    char name[MAXNAME], first[MAXNAME + 128];
    const char *p = names;

    first[0] = '\0';
    while ((p = next_name(p, name)) != NULL) {
        if (lib_open(name, h, why, n))
            return 1;
        if (first[0] == '\0')
            ed_strlcpy(first, why, sizeof first);
    }
    ed_strlcpy(why, first[0] != '\0' ? first : "no library named", n);
    return 0;
}

int ed_dl_bind(const char *const *libs, const char *const *names,
               const size_t *offs, void *tab, char *why, size_t n)
{
    lib_t h[MAXLIB];
    const char *name;
    void *p;
    int nh = 0, i, k, opt, data;

    if (sizeof(void *) != sizeof(void (*)(void))) {
        ed_strlcpy(why, "no run-time loading on this machine", n);
        return 0;
    }
    if (getenv("ETCHDOWN_NODL") != NULL) {      /* (a test) */
        ed_strlcpy(why, "ETCHDOWN_NODL is set", n);
        return 0;
    }
    for (i = 0; libs[i] != NULL && nh < MAXLIB; i++) {
        opt = libs[i][0] == '?';
        if (open_any(libs[i] + opt, &h[nh], why, n))
            nh++;
        else if (!opt)
            return 0;
    }
    for (i = 0; names[i] != NULL; i++) {
        data = names[i][0] == '=';
        name = names[i] + data;
        p = NULL;
        for (k = 0; k < nh && !lib_sym(h[k], name, data, &p); k++)
            ;
        if (k == nh) {
            ed_snprintf(why, n, "no %s%s in the library", name,
                        data ? "" : "()");
            return 0;
        }
        /* (a pointer of the function's own type is there, or one to
           the variable) */
        memcpy((char *)tab + offs[i], &p, sizeof p);
    }
    if (n > 0)
        why[0] = '\0';
    return 1;
}

#endif /* ED_DL */
