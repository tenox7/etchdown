/*
 * speed.c - the speed test of the 3D drivers (see speed.h).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/utsname.h>
#include "port/ed_port.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include "io/autosave.h"
#include "render/demoscn.h"
#include "render/msnap.h"
#include "render/r_ogl.h"
#include "render/r_pex.h"
#include "render/r_phigs.h"
#include "render/r_soft.h"
#include "render/r_xwire.h"
#include "ui/speed.h"
#include "ui/visual.h"
#include "view/nav.h"

#define TW       800            /* the test's window */
#define TH       560
#define SECS      30             /* a test longer than this is stopped */
#define FRAMES   8              /* at most, and at most ... */
#define TEST_MS  500.0          /* ... this long, but two */
#define BLOCK    8              /* pictures are compared by blocks */
#define BETTER   0.9            /* a driver must be this much faster */
#define TAG      "etchdown-speed "

enum { T_CPU, T_GL, T_PHIGS, T_PEX, T_N };

static const char *const names[T_N] = { "cpu", "gl", "phigs", "pex" };

/* Load driver what's library now, where that must be before the
   display opens (ED_DL_EARLY): T_* if it is loaded, else 0 and why. */
static int load_early(const char *what, char *why, size_t n)
{
#ifdef ED_DL_EARLY
    if (strcmp(what, names[T_GL]) == 0)
        return ed_og_load(why, n) ? T_GL : 0;
    if (strcmp(what, names[T_PHIGS]) == 0)
        return ed_ph_load(why, n) ? T_PHIGS : 0;
    if (strcmp(what, names[T_PEX]) == 0)
        return ed_px_load(why, n) ? T_PEX : 0;
#else
    ED_UNUSED(what);
#endif
    if (n > 0)
        why[0] = '\0';
    return 0;
}

/* ---- a test process ------------------------------------------------ */

typedef struct {
    ed_model  m;
    ed_msnap  ms;
    ed_scene  scn;
    ed_style  st;
    ed_camera cam;
} pict;

/* quick: as a frame of a moving view, where the driver has such ones
   (ed_og_paints: it draws no others) */
static void draw(pict *p, ed_backend *be, int quick)
{
    ed_bg bg;
    int i;

    ed_cam_update(&p->cam, TW, TH);
    ed_ms_profile(&p->ms, &p->cam);
    ed_scn_build(&p->scn, &p->cam, &p->st, 0, &bg);
    be->style = ED_STYLE_SHADED;
    if (quick && be->quick != NULL)
        be->quick(be, &p->cam, &p->ms.allf);
    be->begin(be, &p->cam, &bg);
    ed_scn_faces(&p->scn, be, &p->ms.allf);
    for (i = 0; i < p->scn.nb; i++)
        be->lines(be, &p->scn.b[i]);
    be->compose(be, NULL, 0);
    be->present(be);
}

/* a TrueColor pixel's part under mask, 0 .. 255 */
static int part_of(unsigned long pix, unsigned long mask)
{
    if (mask == 0)
        return 0;
    while (!(mask & 1)) {
        mask >>= 1;
        pix >>= 1;
    }
    return (int)((pix & mask) * 255.0 / mask + 0.5);
}

/* A block of what the window shows, as R, G, B bytes in rgb.  X reads
   it; 0: it can't. */
static int block(Display *dpy, Window win, const Visual *vis, int x0,
                 int y0, unsigned char *rgb)
{
    XImage *im;
    unsigned long pix;
    int x, y;

    im = XGetImage(dpy, win, x0, y0, BLOCK, BLOCK, AllPlanes, ZPixmap);
    if (im == NULL)
        return 0;
    for (y = 0; y < BLOCK; y++)
        for (x = 0; x < BLOCK; x++, rgb += 3) {
            pix = XGetPixel(im, x, y);
            rgb[0] = (unsigned char)part_of(pix, vis->red_mask);
            rgb[1] = (unsigned char)part_of(pix, vis->green_mask);
            rgb[2] = (unsigned char)part_of(pix, vis->blue_mask);
        }
    XDestroyImage(im);
    return 1;
}

/* Is what the window shows the picture that the CPU draws?  Some 3D
   libraries draw nothing on boards they don't know, and say nothing.
   By the mean colors of blocks: few colors make patterns.  OpenGL's
   window is OpenGL's alone, also to read: OpenGL reads its picture,
   all at once (a read is slow on some boards), and one it can't read
   is taken as right. */
static int right(pict *p, ed_backend *be, Display *dpy, Window win,
                 const Visual *vis)
{
    ed_backend *sw;
    const unsigned char *ref, *q, *s;
    unsigned char got[3 * BLOCK * BLOCK], *all = NULL;
    int w, h, bx, by, x0, y0, x, y, k, n = 0, good = 0;
    long d[3];

    if (ed_xw_ogl(be) != NULL) {
        all = (unsigned char *)ed_malloc((size_t)TW * TH * 3);
        if (!ed_xw_ogl_read(be, 0, 0, TW, TH, all)) {
            ed_free(all);
            return 1;
        }
    }
    sw = ed_sw_create(TW, TH);
    draw(p, sw, 0);
    ref = ed_sw_pixels(sw, &w, &h);
    for (by = 1; by < 10; by++)
        for (bx = 1; bx < 10; bx++) {
            x0 = TW * bx / 10;
            y0 = TH * by / 10;
            if (all == NULL && !block(dpy, win, vis, x0, y0, got))
                continue;
            d[0] = d[1] = d[2] = 0;
            for (y = 0; y < BLOCK; y++) {
                s = all != NULL ? all + 3 * ((long)(y0 + y) * TW + x0)
                                : got + 3 * y * BLOCK;
                q = ref + 3 * ((long)(y0 + y) * w + x0);
                for (x = 0; x < BLOCK; x++, s += 3, q += 3) {
                    d[0] += s[0] - q[0];
                    d[1] += s[1] - q[1];
                    d[2] += s[2] - q[2];
                }
            }
            for (k = 0; k < 3; k++)
                if (d[k] > 48L * BLOCK * BLOCK ||
                    d[k] < -48L * BLOCK * BLOCK)
                    break;
            n++;
            good += k == 3;
        }
    sw->close(sw);
    ed_free(all);
    return n > 0 && good >= 0.85 * n;
}

int ed_speed_child(const char *display, const char *what)
{
    static pict p;
    static ed_xpal pal;
    Display *dpy;
    XSetWindowAttributes wa;
    ed_visinfo vi;
    ed_backend *be;
    VisualID id = 0;
    ed_ovvis ov;
    Window win;
    XEvent ev;
    char why[120], vid[20];
    double t0, t = 0.0;
    int scr, n, hard, ok = 1, cpu = strcmp(what, "cpu") == 0;

    /* (HP-UX: the driver's library, before the display opens) */
    load_early(what, why, sizeof why);
    dpy = XOpenDisplay(display);
    if (dpy == NULL)
        return 1;
    scr = DefaultScreen(dpy);
    hard = ed_vis_overlay(dpy, scr, 0, &ov) ? 2 : 1;
    if (getenv("ETCHDOWN_SOFT") != NULL)        /* (a test) */
        hard = 0;
    if (strcmp(what, "gl") == 0)
        id = ed_og_visual(dpy, scr, hard);
    else if (strcmp(what, "phigs") == 0)
        id = ed_ph_visual(dpy, scr, 1);
    else if (strcmp(what, "pex") == 0)
        id = ed_px_visual(dpy, scr, 1);
    ed_snprintf(vid, sizeof vid, "0x%lx", (unsigned long)id);
    ed_vis_choose(dpy, scr, id != 0 ? vid : NULL, &vi);
    wa.override_redirect = True;
    wa.background_pixmap = None;
    wa.border_pixel = 0;
    wa.colormap = vi.is_default ? DefaultColormap(dpy, scr)
                                : XCreateColormap(dpy, RootWindow(dpy, scr),
                                                  vi.visual, AllocNone);
    wa.event_mask = ExposureMask;
    win = XCreateWindow(dpy, RootWindow(dpy, scr), 0, 0, TW, TH, 0, vi.depth,
                        InputOutput, vi.visual, CWOverrideRedirect |
                        CWBackPixmap | CWBorderPixel | CWColormap |
                        CWEventMask, &wa);
    XMapRaised(dpy, win);
    XWindowEvent(dpy, win, ExposureMask, &ev);
    ed_xc_palette(&pal, dpy, wa.colormap, vi.cls, vi.depth, vi.cmap_size, 0,
                  vi.is_default ? BlackPixel(dpy, scr) : 1UL,
                  vi.is_default ? WhitePixel(dpy, scr) : 0UL);
    pal.visual = vi.visual;
    be = ed_xw_create(dpy, win, vi.depth, &pal, TW, TH, NULL);
    why[0] = '\0';
    if (strcmp(what, "gl") == 0)
        ok = ed_xw_use_ogl(be, hard, why, sizeof why);
    else if (strcmp(what, "phigs") == 0)
        ok = ed_xw_use_phigs(be, why, sizeof why);
    else if (strcmp(what, "pex") == 0)
        ok = ed_xw_use_pex(be, why, sizeof why);
    if (!ok) {
        printf("%sno %s\n", TAG, why);
        fflush(stdout);
        return 0;
    }

    ed_md_init(&p.m);
    ed_ms_init(&p.ms);
    ed_scn_init(&p.scn);
    p.m.checks = 0;
    ed_ds_build(&p.m, "house");
    ed_ms_build(&p.ms, &p.m, 0, 0);
    ed_ms_attach(&p.ms, &p.scn, 0);
    p.st.axes = p.st.ground = 1;
    ed_cam_init(&p.cam);
    ed_cam_update(&p.cam, TW, TH);
    ed_nav_fit_pts(&p.cam, p.ms.mesh.v, p.ms.mesh.nv);
    draw(&p, be, !cpu);         /* the first one also gets ready */
    for (n = 0; n < FRAMES && (n < 2 || t < TEST_MS); n++) {
        t0 = ed_time_ms();
        ed_cam_orbit(&p.cam, 0.1, 0.0);
        draw(&p, be, !cpu);
        t += ed_time_ms() - t0;
    }
    if (!cpu && !right(&p, be, dpy, win, vi.visual))
        printf("%sno it draws another picture\n", TAG);
    else
        printf("%sms %.1f\n", TAG, t / n);
    fflush(stdout);
    return 0;
}

/* ---- the app's side ------------------------------------------------ */

void ed_speed_early(ed_app *a)
{
#ifdef ED_DL_EARLY
    const char *what = a->dl;
    char why[200];

    if (a->mono)
        return;
    if (what == NULL)
        what = a->ogl == ED_HW_ON ? names[T_GL] :
               a->phigs == ED_HW_ON ? names[T_PHIGS] :
               a->pex == ED_HW_ON ? names[T_PEX] : NULL;
    if (what == NULL)
        return;
    a->early = load_early(what, why, sizeof why);
    if (a->early == 0 && a->verbose)
        fprintf(stderr, "etchdown: %s: %s\n", what, why);
#else
    ED_UNUSED(a);
#endif
}

/* Is driver k in this binary? */
static int built(int k)
{
    switch (k) {
#if defined(ED_HAVE_OGL) || defined(ED_HAVE_IGL) || defined(ED_HAVE_XGL)
    case T_GL:
        return 1;
#endif
#ifdef ED_HAVE_PHIGS
    case T_PHIGS:
        return 1;
#endif
#ifdef ED_HAVE_PEX
    case T_PEX:
        return 1;
#endif
    case T_CPU:
        return 1;
    }
    return 0;
}

/* Test driver k: ms a frame, 0: it can't draw here (why), -1: no
   answer. */
static double test(ed_app *a, int k, char *why, size_t n)
{
    char *argv[6], buf[2048], *s;
    size_t len = 0;
    int fd[2], nul, st;
    long r;
    pid_t pid;

    why[0] = '\0';
    if (a->prog == NULL || pipe(fd) != 0)
        return -1.0;
    argv[0] = (char *)a->prog;
    argv[1] = "-speedchild";
    argv[2] = (char *)names[k];
    argv[3] = "-display";
    argv[4] = DisplayString(a->dpy);
    argv[5] = NULL;
    fflush(stdout);
    fflush(stderr);
    pid = fork();
    if (pid == 0) {
        close(fd[0]);
        dup2(fd[1], 1);
        nul = open("/dev/null", O_WRONLY);
        if (nul >= 0 && !a->verbose)
            dup2(nul, 2);
        alarm(SECS);
        execvp(argv[0], argv);
        _exit(1);
    }
    close(fd[1]);
    if (pid < 0) {
        close(fd[0]);
        return -1.0;
    }
    /* (a library may print more than we keep) */
    for (;;) {
        char c[256];

        r = (long)read(fd[0], c, sizeof c);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;
        if (len + (size_t)r >= sizeof buf) {    /* the last of it */
            memmove(buf, buf + len / 2, len - len / 2);
            len -= len / 2;
        }
        memcpy(buf + len, c, (size_t)r);
        len += (size_t)r;
    }
    close(fd[0]);
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
        ;
    buf[len] = '\0';
    s = strstr(buf, TAG);
    if (s == NULL)
        return -1.0;
    s += strlen(TAG);
    if (strncmp(s, "ms ", 3) == 0)
        return atof(s + 3);
    if (strncmp(s, "no ", 3) == 0)
        ed_strlcpy(why, s + 3, n);
    if ((s = strchr(why, '\n')) != NULL)
        *s = '\0';
    return 0.0;
}

/* what an answer is for: this machine, display and binary */
static void make_key(ed_app *a, char *buf, size_t n)
{
    struct utsname u;
    int k;
    size_t at;

    memset(&u, 0, sizeof u);
    uname(&u);
    ed_snprintf(buf, n, "%s %s %s, %s %s %d, %dx%d %d, %s", u.nodename,
                u.sysname, u.release, DisplayString(a->dpy),
                ServerVendor(a->dpy), VendorRelease(a->dpy),
                DisplayWidth(a->dpy, a->scr), DisplayHeight(a->dpy, a->scr),
                DefaultDepth(a->dpy, a->scr), ED_VERSION);
    for (k = T_GL; k < T_N; k++)
        if (built(k)) {
            at = strlen(buf);
            ed_snprintf(buf + at, n - at, " %s", names[k]);
        }
}

/* The answer for key in the file: T_*, -1 none.  Its lines: the name,
   a blank, the key; the last one counts. */
static int look_up(const char *file, const char *key)
{
    char *d, *s, *e;
    size_t len;
    int k, got = -1;

    if (!ed_file_exists(file) || !ed_file_read(file, &d, &len, NULL, 0))
        return -1;
    for (s = d; *s != '\0'; s = e) {
        for (e = s; *e != '\0' && *e != '\n'; e++)
            ;
        if (*e == '\n')
            *e++ = '\0';
        for (k = 0; k < T_N; k++) {
            len = strlen(names[k]);
            if (strncmp(s, names[k], len) == 0 && s[len] == ' ' &&
                strcmp(s + len + 1, key) == 0)
                got = k;
        }
    }
    ed_free(d);
    return got;
}

static int *mode_of(ed_app *a, int k)
{
    return k == T_GL ? &a->ogl : k == T_PHIGS ? &a->phigs : &a->pex;
}

/* SGI's boards with overlay planes: OpenGL is the one, if the board
   draws (ed_og_visual, by the renderer).  On IMPACT and VPro real models
   draw several times faster than on the CPU.  The test's house is too
   small to show it, and a VPro's frames wait for the screen's refresh.
   The Indy's XL24 (hard 2) is tested: much of its OpenGL is the CPU's. */
static int sgi_gl(ed_app *a)
{
#ifdef OC_IRIX6
    ed_ovvis ov;

    return ed_vis_overlay(a->dpy, a->scr, 0, &ov) &&
           ed_og_visual(a->dpy, a->scr, 1) != 0;
#else
    ED_UNUSED(a);
    return 0;
#endif
}

void ed_speed_pick(ed_app *a, int again)
{
    char dir[1024], file[1100], key[700], why[200];
    double ms[T_N];
    int use[T_N], k, n = 0, best, saves;
    FILE *f;

    for (k = T_GL; k < T_N; k++) {
        use[k] = built(k) && *mode_of(a, k) == ED_HW_AUTO;
        n += use[k];
        if (built(k) && *mode_of(a, k) == ED_HW_ON)
            return;                     /* the user knows */
    }
    if (n == 0)
        return;
    if (use[T_GL] && sgi_gl(a)) {
        if (a->verbose)
            fprintf(stderr, "etchdown: OpenGL with overlay planes: no "
                    "speed test\n");
        for (k = T_GL + 1; k < T_N; k++)
            *mode_of(a, k) = ED_HW_OFF;
        return;
    }
    make_key(a, key, sizeof key);
    saves = ed_as_dir(dir, sizeof dir);
    if (saves)
        ed_snprintf(file, sizeof file, "%s/speed", dir);
    best = saves && !again ? look_up(file, key) : -1;
    if (best < 0 || (best != T_CPU && !use[best])) {
        fprintf(stderr, "etchdown: testing what draws fastest here "
                "(only once) ...\n");
        XSync(a->dpy, False);
        best = T_CPU;
        ms[T_CPU] = test(a, T_CPU, why, sizeof why);
        if (ms[T_CPU] <= 0.0)
            return;
        fprintf(stderr, "etchdown: cpu: %.0f ms a frame\n", ms[T_CPU]);
        for (k = T_GL; k < T_N; k++) {
            if (!use[k])
                continue;
            ms[k] = test(a, k, why, sizeof why);
            if (ms[k] > 0.0)
                fprintf(stderr, "etchdown: %s: %.0f ms a frame\n",
                        names[k], ms[k]);
            else
                fprintf(stderr, "etchdown: %s: %s\n", names[k],
                        ms[k] < 0.0 ? "no answer" : why);
            if (ms[k] > 0.0 && ms[k] < BETTER * ms[best])
                best = k;
        }
        /* (a driver that gave no answer crashed or hung: not used, and
           not tried at each start) */
        if (saves) {
            f = fopen(file, "a");
            if (f != NULL) {
                fprintf(f, "%s %s\n", names[best], key);
                fclose(f);
            }
        }
    } else if (a->verbose) {
        fprintf(stderr, "etchdown: the speed test chose %s (-speedtest "
                "tests again)\n", names[best]);
    }
    for (k = T_GL; k < T_N; k++) {
        if (k != best)
            *mode_of(a, k) = ED_HW_OFF;
        else if (k != T_GL)
            *mode_of(a, k) = ED_HW_ON;  /* also under 12 bits */
    }
}

void ed_speed_settle(ed_app *a)
{
#ifdef ED_DL_EARLY
    char **argv;
    int k, i;

    for (k = T_GL; k < T_N; k++) {
        if (!built(k) || *mode_of(a, k) == ED_HW_OFF)
            continue;
        if (a->early == k)
            continue;           /* the one that is loaded */
        /* none is loaded (and this is not a start for one): start
           again with this one's library */
        if (a->early == 0 && a->dl == NULL && a->argv0 != NULL &&
            a->prog != NULL &&
            (k == T_GL ? ed_og_there() : k == T_PHIGS ? ed_ph_there()
                                                      : ed_px_there())) {
            argv = (char **)ed_malloc(((size_t)a->argc0 + 3) *
                                      sizeof *argv);
            for (i = 0; i < a->argc0; i++)
                argv[i] = a->argv0[i];
            argv[i++] = "-dl";
            argv[i++] = (char *)names[k];
            argv[i] = NULL;
            if (a->verbose)
                fprintf(stderr, "etchdown: starting again with %s\n",
                        names[k]);
            fflush(stdout);
            fflush(stderr);
            fcntl(ConnectionNumber(a->dpy), F_SETFD, FD_CLOEXEC);
            execvp(a->prog, argv);
            ed_free(argv);      /* it did not start: without it */
        }
        *mode_of(a, k) = ED_HW_OFF;
    }
#else
    ED_UNUSED(a);
#endif
}
