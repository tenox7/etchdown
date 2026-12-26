/*
 * macos/launch.c - the program of EtchDown.app (macOS only).
 *
 * The application is Xsdl (an X server in a window), IceWM and etchdown.
 * This process becomes Xsdl, so the Dock shows one EtchDown.  A child
 * waits until Xsdl is ready (-displayfd), starts IceWM, waits until IceWM
 * manages windows, then starts etchdown.  When etchdown ends, the child
 * ends IceWM and Xsdl.  When the Xsdl window closes, etchdown and IceWM
 * lose their display and end.  Output goes to ~/Library/Logs/EtchDown.log.
 *
 * Contents/MacOS:     EtchDown (this), Xsdl, xkbcomp, icewm, etchdown-x11
 * Contents/Resources: icewm/ (IceWM's settings and theme), fonts.conf,
 *                     X11/locale, xkb, fonts (Xsdl's)
 */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <mach-o/dyld.h>
#include <X11/Xlib.h>

static char here[PATH_MAX];             /* Contents/MacOS */
static char res[PATH_MAX];              /* Contents/Resources */

static void path(char *out, const char *dir, const char *name)
{
    snprintf(out, PATH_MAX, "%s/%s", dir, name);
}

static pid_t start(const char *prog, char **argv)
{
    pid_t p = fork();

    if (p == 0) {
        execv(prog, argv);
        fprintf(stderr, "EtchDown: cannot start %s: %s\n", prog,
                strerror(errno));
        _exit(127);
    }
    return p;
}

static void reap(pid_t p)
{
    int st;

    while (waitpid(p, &st, 0) < 0 && errno == EINTR)
        ;
}

/* A window manager owns the selection WM_S0 once it manages windows
   (ICCCM): then etchdown's window opens maximized.  At most 5 s. */
static void wait_wm(const char *disp)
{
    Display *d;
    Atom a;
    int i;

    d = XOpenDisplay(disp);
    if (d == NULL)
        return;
    a = XInternAtom(d, "WM_S0", False);
    for (i = 0; i < 100 && XGetSelectionOwner(d, a) == None; i++)
        usleep(50000);
    XCloseDisplay(d);
}

static void session(int fd, pid_t xsdl, int argc, char **argv)
{
    char buf[32], disp[40], prog[PATH_MAX], cfg[PATH_MAX];
    char *wm_argv[2], **ed_argv;
    ssize_t n;
    int i, j;
    pid_t wm, ed;

    n = read(fd, buf, sizeof buf - 1);  /* Xsdl: "N\n" when it is ready */
    close(fd);
    if (n <= 0)
        return;                         /* Xsdl did not start */
    buf[n] = '\0';
    buf[strcspn(buf, "\r\n")] = '\0';
    snprintf(disp, sizeof disp, ":%s", buf);
    setenv("DISPLAY", disp, 1);
    path(cfg, res, "icewm");
    setenv("ICEWM_PRIVCFG", cfg, 1);

    path(prog, here, "icewm");
    wm_argv[0] = "icewm";
    wm_argv[1] = NULL;
    wm = start(prog, wm_argv);
    wait_wm(disp);

    ed_argv = calloc((size_t)argc + 1, sizeof *ed_argv);
    if (ed_argv == NULL)
        return;
    ed_argv[0] = "etchdown";
    for (i = 1, j = 1; i < argc; i++)   /* not the Finder's -psn_0_123 */
        if (strncmp(argv[i], "-psn_", 5) != 0)
            ed_argv[j++] = argv[i];
    path(prog, here, "etchdown-x11");
    ed = start(prog, ed_argv);
    reap(ed);

    kill(wm, SIGTERM);
    reap(wm);
    if (getppid() == xsdl)              /* not launchd, if Xsdl ended */
        kill(xsdl, SIGTERM);
}

int main(int argc, char **argv)
{
    char exe[PATH_MAX], real[PATH_MAX], prog[PATH_MAX], file[PATH_MAX];
    char fds[16], *p;
    const char *home;
    uint32_t size = sizeof exe;
    int fd[2], log;
    pid_t xsdl, kid;

    if (_NSGetExecutablePath(exe, &size) != 0 ||
        realpath(exe, real) == NULL || (p = strrchr(real, '/')) == NULL)
        return 1;
    *p = '\0';
    snprintf(here, sizeof here, "%s", real);
    snprintf(res, sizeof res, "%.*s/Resources", (int)(p - real) - 6, real);

    home = getenv("HOME");
    if (home != NULL) {
        snprintf(file, sizeof file, "%s/Library/Logs/EtchDown.log", home);
        log = open(file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (log >= 0) {
            dup2(log, 1);
            dup2(log, 2);
            close(log);
        }
    }
    path(file, res, "fonts.conf");
    setenv("FONTCONFIG_FILE", file, 1);
    path(file, res, "X11/locale");
    setenv("XLOCALEDIR", file, 1);
    unsetenv("LIBGL_ALWAYS_INDIRECT");

    if (pipe(fd) != 0)
        return 1;
    xsdl = getpid();
    kid = fork();
    if (kid == 0) {
        close(fd[1]);
        session(fd[0], xsdl, argc, argv);
        _exit(0);
    }
    close(fd[0]);
    snprintf(fds, sizeof fds, "%d", fd[1]);
    path(prog, here, "Xsdl");
    execl(prog, "Xsdl", "-displayfd", fds, "-resizeable",
          "-geometry", "1280x800x24", "-title", "EtchDown",
          "-nolisten", "tcp", (char *)NULL);
    fprintf(stderr, "EtchDown: cannot start %s: %s\n", prog,
            strerror(errno));
    if (kid > 0)
        kill(kid, SIGTERM);
    return 1;
}
