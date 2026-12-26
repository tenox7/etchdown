/*
 * ndof.c - 6DOF devices (see ndof.h).
 *
 * The axes: spacenavd's are x right, y up, z into the screen, with
 * rotations to match; Blender turns them into its own with
 * (x, y, -z) and (-rx, -ry, rz) (GHOST_NDOFManagerUnix.cc), and so does
 * this.  The other ways are first made into spacenavd's axes the way
 * spacenavd itself makes them (dev.c, dev_serial.c).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Intrinsic.h>
#include "port/ed_port.h"
#include "ui/ndof.h"

#if defined(ED_HAVE_SPNAV) || defined(OC_LINUX)
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/time.h>
#endif
#ifdef ED_HAVE_SPNAV
#include <sys/socket.h>
#include <sys/un.h>
#endif
#ifdef ED_HAVE_XI
#include <X11/extensions/XInput.h>
#endif
#ifdef OC_LINUX
#include <sys/ioctl.h>
#include <linux/input.h>
#endif

#define UNIT 350.0              /* device units for 1.0 */

const char *const ed_ndof_words[ED_NDOF_NWAYS] = {
    "off", "auto", "spacenavd", "magellan", "xinput", "evdev"
};

struct ed_ndof {
    XtAppContext app;
    Display *dpy;
    Window   shell, view;
    int      way;
    ed_ndof_motion_fn motion;
    ed_ndof_button_fn button;
    void    *ctx;
    int      verbose;
    char     name[96];
    int      vid, pid;          /* USB ids, 0 if not known */
    const unsigned char *map;   /* raw button -> ED_NB_* */
    int      nmap;
    unsigned long mask;         /* raw buttons there are */
    double   raw[6];            /* the last motion, spacenavd's axes */
    double   said;              /* -v: when the axes were last printed */

    /* spacenavd, evdev */
    int      fd;
    XtInputId in;
    int      proto;             /* spacenavd's protocol: 0 or 1 */
    unsigned char buf[32];
    int      nbuf;

    /* Magellan */
    Atom     a_motion, a_press, a_release;

    /* X Input */
#ifdef ED_HAVE_XI
    XDevice *xdev;
    int      xi_motion, xi_press, xi_release;
#endif

    /* evdev */
    int      ev_rel;            /* axes are EV_REL, not EV_ABS */
    int      ev_min[6], ev_max[6];
    int      ev_base;           /* the first key code: button 0 */
    int      ev_flip;           /* USB devices: spacenavd's swap and
                                   invert of y and z (dev.c) */
};

int ed_ndof_way(const char *w)
{
    int i;

    for (i = 0; w != NULL && i < ED_NDOF_NWAYS; i++)
        if (strcmp(w, ed_ndof_words[i]) == 0)
            return i;
    return ED_NDOF_AUTO;
}

int ed_ndof_built(int way)
{
    switch (way) {
#ifdef ED_HAVE_SPNAV
    case ED_NDOF_SPNAV: return 1;
#endif
#ifdef ED_HAVE_XI
    case ED_NDOF_XINPUT: return 1;
#endif
#ifdef OC_LINUX
    case ED_NDOF_EVDEV: return 1;
#endif
    case ED_NDOF_OFF:
    case ED_NDOF_AUTO:
    case ED_NDOF_MAGELLAN:
        return 1;
    default:
        return 0;
    }
}

/* ---- Blender's button tables (GHOST_NDOFManager.cc) ------------------ */

/* SpacePilot Pro uses all of these; SpaceMouse Pro and the
   SpaceNavigator some, as their masks say */
static const unsigned char map_shared[] = {
    ED_NB_MENU, ED_NB_FIT, ED_NB_TOP, ED_NB_LEFT, ED_NB_RIGHT, ED_NB_FRONT,
    ED_NB_BOTTOM, ED_NB_BACK, ED_NB_ROLL_CW, ED_NB_ROLL_CCW, ED_NB_ISO1,
    ED_NB_ISO2, ED_NB_1, ED_NB_2, ED_NB_3, ED_NB_4, ED_NB_5, ED_NB_6,
    ED_NB_7, ED_NB_8, ED_NB_9, ED_NB_10, ED_NB_ESC, ED_NB_ALT,
    ED_NB_SHIFT, ED_NB_CTRL, ED_NB_ROTATE, ED_NB_PANZOOM, ED_NB_DOMINANT,
    ED_NB_PLUS, ED_NB_MINUS
};

static const unsigned char map_explorer[] = {
    ED_NB_1, ED_NB_2, ED_NB_TOP, ED_NB_LEFT, ED_NB_RIGHT, ED_NB_FRONT,
    ED_NB_ESC, ED_NB_ALT, ED_NB_SHIFT, ED_NB_CTRL, ED_NB_FIT, ED_NB_MENU,
    ED_NB_PLUS, ED_NB_MINUS, ED_NB_ROTATE
};

/* the older SpacePilot, without Pro; its last one is Config */
static const unsigned char map_pilot[] = {
    ED_NB_1, ED_NB_2, ED_NB_3, ED_NB_4, ED_NB_5, ED_NB_6, ED_NB_TOP,
    ED_NB_LEFT, ED_NB_RIGHT, ED_NB_FRONT, ED_NB_ESC, ED_NB_ALT,
    ED_NB_SHIFT, ED_NB_CTRL, ED_NB_FIT, ED_NB_MENU, ED_NB_PLUS,
    ED_NB_MINUS, ED_NB_DOMINANT, ED_NB_ROTATE, ED_NB_NONE
};

static const unsigned char map_generic[] = {
    ED_NB_1, ED_NB_2, ED_NB_3, ED_NB_4, ED_NB_5, ED_NB_6, ED_NB_7,
    ED_NB_8, ED_NB_9, ED_NB_10, ED_NB_11, ED_NB_12
};

#define NMAP(m) ((int)(sizeof (m) / sizeof (m)[0]))

/* The table for a device, by its USB ids (as Blender's setDevice). */
static void pick_map(ed_ndof *n)
{
    int nb = 0;

    n->map = map_generic;
    n->nmap = NMAP(map_generic);
    n->mask = 0;
    if (n->vid == 0x046d) {
        switch (n->pid) {
        case 0xc626: case 0xc628:       /* SpaceNavigator (Notebook) */
            n->map = map_shared;
            nb = 2;
            break;
        case 0xc627:                    /* SpaceExplorer */
            n->map = map_explorer;
            nb = NMAP(map_explorer);
            break;
        case 0xc629:                    /* SpacePilot Pro */
            n->map = map_shared;
            nb = 31;
            break;
        case 0xc62b:                    /* SpaceMouse Pro */
            n->map = map_shared;
            nb = 27;
            n->mask = 0x07C0F137UL;
            break;
        case 0xc625:                    /* SpacePilot */
            n->map = map_pilot;
            nb = NMAP(map_pilot);
            break;
        }
    } else if (n->vid == 0x256f) {
        switch (n->pid) {
        case 0xc62e: case 0xc62f: case 0xc658:  /* SpaceMouse Wireless */
            n->map = map_shared;
            nb = 2;
            break;
        case 0xc631: case 0xc632: case 0xc638: case 0xc652:
            n->map = map_shared;                /* ... Pro Wireless */
            nb = 27;
            n->mask = 0x07C0F137UL;
            break;
        }
    }
    if (nb > 0)
        n->nmap = nb;
    if (n->mask == 0)
        n->mask = n->nmap >= 32 ? ~0UL : (1UL << n->nmap) - 1UL;
}

static void button(ed_ndof *n, int raw, int press)
{
    int nb = ED_NB_NONE;

    if (raw >= 0 && raw < n->nmap && raw < 32 && (n->mask >> raw) & 1UL)
        nb = n->map[raw];
    if (n->verbose)
        fprintf(stderr, "etchdown: 3D mouse button %d (%d) %s\n", raw, nb,
                press ? "down" : "up");
    if (n->button != NULL)
        n->button(n->ctx, nb, raw, press);
}

/* spacenavd's axes in n->raw, to Blender's */
static void motion(ed_ndof *n)
{
    double t[3], r[3];

    t[0] = n->raw[0] / UNIT;
    t[1] = n->raw[1] / UNIT;
    t[2] = -n->raw[2] / UNIT;
    r[0] = -n->raw[3] / UNIT;
    r[1] = -n->raw[4] / UNIT;
    r[2] = n->raw[5] / UNIT;
    if (n->verbose && ed_time_ms() - n->said > 250.0) {
        n->said = ed_time_ms();
        fprintf(stderr, "etchdown: 3D mouse %.0f %.0f %.0f  %.0f %.0f %.0f\n",
                n->raw[0], n->raw[1], n->raw[2], n->raw[3], n->raw[4],
                n->raw[5]);
    }
    if (n->motion != NULL)
        n->motion(n->ctx, t, r);
}

/* ---- spacenavd ------------------------------------------------------ */

#ifdef ED_HAVE_SPNAV

#define REQ_TAG          0x7faa0000
#define REQ_CHANGE_PROTO 0x5500
#define REQ_DEV_NAME     0x2000
#define REQ_DEV_USBID    0x2004
#define UEV_MOTION 0
#define UEV_PRESS  1
#define UEV_RELEASE 2
#define UEV_DEV    3

/* Read exactly len bytes within ms milliseconds; 0 if not. */
static int read_for(int fd, void *buf, int len, int ms)
{
    char *p = (char *)buf;
    double end = ed_time_ms() + ms;
    struct timeval tv;
    fd_set rs;
    int k, left;

    while (len > 0) {
        left = (int)(end - ed_time_ms());
        if (left <= 0)
            return 0;
        FD_ZERO(&rs);
        FD_SET(fd, &rs);
        tv.tv_sec = left / 1000;
        tv.tv_usec = (left % 1000) * 1000L;
        k = select(fd + 1, &rs, NULL, NULL, &tv);
        if (k < 0 && errno == EINTR)
            continue;
        if (k <= 0)
            return 0;
        k = (int)read(fd, p, (size_t)len);
        if (k < 0 && (errno == EINTR || errno == EAGAIN))
            continue;
        if (k <= 0)
            return 0;
        p += k;
        len -= k;
    }
    return 1;
}

/* One reply to a protocol-1 request, past any events before it.  The
   answer's data[] in d; 0 if none came. */
static int spnav_ask(ed_ndof *n, int req, ed_i32 d[7])
{
    ed_i32 q[8];
    int i;

    memset(q, 0, sizeof q);
    q[0] = REQ_TAG | req;
    if (write(n->fd, q, sizeof q) != (int)sizeof q)
        return 0;
    for (i = 0; i < 64; i++) {
        if (!read_for(n->fd, q, (int)sizeof q, 500))
            return 0;
        if (q[0] == (REQ_TAG | req)) {
            memcpy(d, q + 1, 7 * sizeof (ed_i32));
            return 1;
        }
    }
    return 0;
}

/* The device's name: chunks of 24 bytes, the first with the whole
   length, the rest with what is left (proto.c). */
static void spnav_name(ed_ndof *n)
{
    ed_i32 d[7], q[8];
    char s[96];
    int len, done = 0, got = 0, k, c;

    if (!spnav_ask(n, REQ_DEV_NAME, d) || d[6] < 0)
        return;
    len = d[6] & 0xffff;
    while (done < len) {
        c = len - done < 24 ? len - done : 24;
        k = c < (int)sizeof s - 1 - got ? c : (int)sizeof s - 1 - got;
        if (k > 0) {
            memcpy(s + got, d, (size_t)k);
            got += k;
        }
        done += c;
        if (done >= len)
            break;
        if (!read_for(n->fd, q, (int)sizeof q, 500) ||
            q[0] != (REQ_TAG | REQ_DEV_NAME))
            break;
        memcpy(d, q + 1, sizeof d);
    }
    s[got] = '\0';
    if (got > 0)
        ed_snprintf(n->name, sizeof n->name, "%s", s);
}

static void spnav_input(XtPointer client, int *fd, XtInputId *id)
{
    ed_ndof *n = (ed_ndof *)client;
    ed_i32 ev[8];
    int k, i;

    ED_UNUSED(fd);
    ED_UNUSED(id);
    for (;;) {
        k = (int)read(n->fd, n->buf + n->nbuf, sizeof n->buf - n->nbuf);
        if (k < 0 && errno == EINTR)
            continue;
        if (k < 0 && errno == EAGAIN)
            return;
        if (k <= 0) {               /* the daemon went away */
            if (n->verbose)
                fprintf(stderr, "etchdown: spacenavd closed the socket\n");
            XtRemoveInput(n->in);
            n->in = 0;
            close(n->fd);
            n->fd = -1;
            for (i = 0; i < 6; i++)
                n->raw[i] = 0.0;
            motion(n);
            return;
        }
        n->nbuf += k;
        if (n->nbuf < (int)sizeof n->buf)
            continue;
        n->nbuf = 0;
        memcpy(ev, n->buf, sizeof ev);
        switch (ev[0]) {
        case UEV_MOTION:
            for (i = 0; i < 6; i++)
                n->raw[i] = ev[i + 1];
            motion(n);
            break;
        case UEV_PRESS:
        case UEV_RELEASE:
            button(n, ev[1], ev[0] == UEV_PRESS);
            break;
        case UEV_DEV:                   /* another device: its table */
            n->vid = ev[4];
            n->pid = ev[5];
            pick_map(n);
            break;
        }
    }
}

static int open_spnav(ed_ndof *n, const char *path)
{
    struct sockaddr_un sa;
    ed_i32 msg, d[7];
    const char *p = path;

    if (p == NULL || p[0] == '\0')
        p = getenv("SPNAV_SOCKET");
    if (p == NULL || p[0] == '\0')
        p = "/var/run/spnav.sock";
    if (strlen(p) >= sizeof sa.sun_path)
        return 0;
    n->fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (n->fd < 0)
        return 0;
    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    strcpy(sa.sun_path, p);
    if (connect(n->fd, (struct sockaddr *)&sa, sizeof sa) != 0) {
        close(n->fd);
        n->fd = -1;
        return 0;
    }
    /* Protocol 1 for the device's ids: an old daemon takes the request
       for a sensitivity that is not a number and says nothing. */
    msg = REQ_TAG | REQ_CHANGE_PROTO | 1;
    n->proto = 0;
    if (write(n->fd, &msg, sizeof msg) == (int)sizeof msg) {
        while (read_for(n->fd, &msg, (int)sizeof msg, 300)) {
            if ((msg & ~0xff) == (REQ_TAG | REQ_CHANGE_PROTO)) {
                n->proto = msg & 0xff;
                break;
            }
            /* the start of an event sent before the answer */
            if (!read_for(n->fd, n->buf, 28, 300))
                break;
        }
    }
    ed_snprintf(n->name, sizeof n->name, "6DOF device");
    if (n->proto >= 1) {
        if (spnav_ask(n, REQ_DEV_USBID, d) && d[6] == 0) {
            n->vid = d[0];
            n->pid = d[1];
        }
        spnav_name(n);
    }
    pick_map(n);
    fcntl(n->fd, F_SETFL, fcntl(n->fd, F_GETFL) | O_NONBLOCK);
    n->nbuf = 0;
    n->in = XtAppAddInput(n->app, n->fd, (XtPointer)XtInputReadMask,
                          spnav_input, (XtPointer)n);
    ed_snprintf(n->name + strlen(n->name), sizeof n->name - strlen(n->name),
                ", through spacenavd");
    return 1;
}

#endif /* ED_HAVE_SPNAV */

/* ---- the Magellan X11 protocol -------------------------------------- */

#define MAG_SET_WINDOW 27695    /* CommandEvent: send events here */

static int open_magellan(ed_ndof *n)
{
    Atom wa = XInternAtom(n->dpy, "MagellanWindow", True), type;
    Atom cmd;
    int fmt;
    unsigned long cnt, after;
    unsigned char *data = NULL;
    Window mw;
    XEvent ev;

    if (wa == None ||
        XGetWindowProperty(n->dpy, DefaultRootWindow(n->dpy), wa, 0L, 1L,
                           False, AnyPropertyType, &type, &fmt, &cnt,
                           &after, &data) != Success || data == NULL)
        return 0;
    mw = cnt == 1 && fmt == 32 ? (Window)*(unsigned long *)data : None;
    XFree(data);
    cmd = XInternAtom(n->dpy, "CommandEvent", True);
    if (mw == None || cmd == None)
        return 0;
    n->a_motion = XInternAtom(n->dpy, "MotionEvent", False);
    n->a_press = XInternAtom(n->dpy, "ButtonPressEvent", False);
    n->a_release = XInternAtom(n->dpy, "ButtonReleaseEvent", False);
    memset(&ev, 0, sizeof ev);
    ev.xclient.type = ClientMessage;
    ev.xclient.display = n->dpy;
    ev.xclient.window = mw;
    ev.xclient.message_type = cmd;
    ev.xclient.format = 16;
    ev.xclient.data.s[0] = (short)((n->shell >> 16) & 0xffff);
    ev.xclient.data.s[1] = (short)(n->shell & 0xffff);
    ev.xclient.data.s[2] = MAG_SET_WINDOW;
    XSendEvent(n->dpy, mw, False, 0L, &ev);
    XFlush(n->dpy);
    pick_map(n);
    ed_snprintf(n->name, sizeof n->name,
                "6DOF device, through the Magellan X protocol");
    return 1;
}

static int magellan_event(ed_ndof *n, XEvent *ev)
{
    XClientMessageEvent *c = &ev->xclient;
    int i;

    if (ev->type != ClientMessage || c->format != 16 || n->a_motion == None)
        return 0;
    if (c->message_type == n->a_motion) {
        for (i = 0; i < 6; i++)
            n->raw[i] = c->data.s[i + 2];
        motion(n);
        return 1;
    }
    if (c->message_type == n->a_press || c->message_type == n->a_release) {
        button(n, c->data.s[2], c->message_type == n->a_press);
        return 1;
    }
    return 0;
}

/* ---- X Input -------------------------------------------------------- */

#ifdef ED_HAVE_XI

static int name_has(const char *s, const char *w)
{
    size_t k = strlen(w);

    for (; s != NULL && *s != '\0'; s++) {
        size_t i;
        for (i = 0; i < k; i++) {
            int a = s[i], b = w[i];
            if (a >= 'A' && a <= 'Z')
                a += 'a' - 'A';
            if (a != b)
                break;
        }
        if (i == k)
            return 1;
    }
    return 0;
}

static int open_xinput(ed_ndof *n, const char *path, int any)
{
    int major, ev0, err0, nd, i, j, nb = 0, found = -1;
    XDeviceInfo *di;
    XAnyClassPtr cl;
    XEventClass cls[3];
    Atom sb = XInternAtom(n->dpy, XI_SPACEBALL, True);

    if (!XQueryExtension(n->dpy, "XInputExtension", &major, &ev0, &err0))
        return 0;
    di = XListInputDevices(n->dpy, &nd);
    if (di == NULL)
        return 0;
    for (i = 0; i < nd && found < 0; i++) {
        if (di[i].use != IsXExtensionDevice)
            continue;
        if (path != NULL && path[0] != '\0') {
            if (strcmp(di[i].name, path) == 0)
                found = i;
        } else if ((sb != None && di[i].type == sb) ||
                   name_has(di[i].name, "magellan") ||
                   name_has(di[i].name, "spaceball") ||
                   (any && (name_has(di[i].name, "3dconnexion") ||
                            name_has(di[i].name, "spacemouse") ||
                            name_has(di[i].name, "spacenavigator")))) {
            found = i;
        }
    }
    if (found >= 0) {
        cl = di[found].inputclassinfo;
        for (j = 0; j < di[found].num_classes; j++) {
            if (cl->class == ButtonClass)
                nb = ((XButtonInfo *)cl)->num_buttons;
            cl = (XAnyClassPtr)((char *)cl + cl->length);
        }
        n->xdev = XOpenDevice(n->dpy, di[found].id);
        ed_snprintf(n->name, sizeof n->name, "%s, an X Input device",
                    di[found].name);
    }
    XFreeDeviceList(di);
    if (n->xdev == NULL)
        return 0;
    DeviceMotionNotify(n->xdev, n->xi_motion, cls[0]);
    DeviceButtonPress(n->xdev, n->xi_press, cls[1]);
    DeviceButtonRelease(n->xdev, n->xi_release, cls[2]);
    /* they go to the keyboard focus, our shell, or what in it is under
       the pointer */
    XSelectExtensionEvent(n->dpy, n->view, cls, 3);
    XSelectExtensionEvent(n->dpy, n->shell, cls, 3);
    pick_map(n);
    if (nb > 0 && nb < n->nmap)
        n->nmap = nb;
    return 1;
}

static int xinput_event(ed_ndof *n, XEvent *ev)
{
    int i;

    if (n->xdev == NULL)
        return 0;
    if (ev->type == n->xi_motion) {
        XDeviceMotionEvent *m = (XDeviceMotionEvent *)ev;
        for (i = 0; i < m->axes_count; i++)
            if (m->first_axis + i < 6)
                n->raw[m->first_axis + i] = m->axis_data[i];
        /* a Magellan's z axes are the other way (dev_serial.c) */
        n->raw[2] = -n->raw[2];
        n->raw[5] = -n->raw[5];
        motion(n);
        n->raw[2] = -n->raw[2];
        n->raw[5] = -n->raw[5];
        return 1;
    }
    if (ev->type == n->xi_press || ev->type == n->xi_release) {
        XDeviceButtonEvent *b = (XDeviceButtonEvent *)ev;
        button(n, (int)b->button - 1, ev->type == n->xi_press);
        return 1;
    }
    return 0;
}

#endif /* ED_HAVE_XI */

/* ---- Linux evdev ---------------------------------------------------- */

#ifdef OC_LINUX

#define BITS(n) (((n) + 8 * sizeof (unsigned long) - 1) / \
                 (8 * sizeof (unsigned long)))
#define HAS(a, b) (((a)[(b) / (8 * sizeof (unsigned long))] >> \
                    ((b) % (8 * sizeof (unsigned long)))) & 1UL)

/* A 6DOF device by its ids: spacenavd's list (dev.c) */
static int is_6dof(int vid, int pid)
{
    static const int logi[] = {
        0xc603, 0xc605, 0xc606, 0xc621, 0xc623, 0xc625, 0xc626, 0xc627,
        0xc628, 0xc629, 0xc62b, 0xc640
    };
    static const int not3d[] = {        /* 3Dconnexion's other devices */
        0xc650, 0xc651, 0xc654, 0xc655, 0xc656, 0xc657, 0xc658, 0xc664,
        0xc668, 0xc665, 0xc62c, 0xc641
    };
    int i;

    if (vid == 0x046d) {
        for (i = 0; i < NMAP(logi); i++)
            if (pid == logi[i])
                return 1;
    } else if (vid == 0x256f) {
        for (i = 0; i < NMAP(not3d); i++)
            if (pid == not3d[i])
                return 0;
        return 1;
    }
    return 0;
}

static void evdev_input(XtPointer client, int *fd, XtInputId *id)
{
    ed_ndof *n = (ed_ndof *)client;
    struct input_event ie[32];
    int k, i, a, moved = 0;
    double v;

    ED_UNUSED(fd);
    ED_UNUSED(id);
    for (;;) {
        k = (int)read(n->fd, ie, sizeof ie);
        if (k < 0 && errno == EINTR)
            continue;
        if (k < 0 && errno == EAGAIN)
            break;
        if (k <= 0) {                   /* unplugged */
            if (n->verbose)
                fprintf(stderr, "etchdown: %s is gone\n", n->name);
            XtRemoveInput(n->in);
            n->in = 0;
            close(n->fd);
            n->fd = -1;
            for (i = 0; i < 6; i++)
                n->raw[i] = 0.0;
            motion(n);
            return;
        }
        for (i = 0; i < k / (int)sizeof ie[0]; i++) {
            a = ie[i].code;
            switch (ie[i].type) {
            case EV_REL:
            case EV_ABS:
                if (a > 5 || (ie[i].type == EV_REL) != n->ev_rel)
                    break;
                v = ie[i].value;
                if (!n->ev_rel && n->ev_max[a] > n->ev_min[a])
                    v = (v - n->ev_min[a]) * 2.0 * UNIT /
                        (n->ev_max[a] - n->ev_min[a]) - UNIT;
                /* USB devices: y and z swapped, both turned, as in
                   spacenavd */
                if (n->ev_flip) {
                    static const int sw[6] = { 0, 2, 1, 3, 5, 4 };
                    a = sw[a];
                    if (a != 0 && a != 3)
                        v = -v;
                }
                n->raw[a] = v;
                moved = 1;
                break;
            case EV_KEY:
                if (ie[i].value != 2)   /* not autorepeat */
                    button(n, a - n->ev_base, ie[i].value != 0);
                break;
            case EV_SYN:
                if (moved)
                    motion(n);
                moved = 0;
                break;
            }
        }
    }
    if (moved)
        motion(n);
}

static int try_evdev(ed_ndof *n, const char *file, int any)
{
    unsigned long rel[BITS(REL_CNT)], abs_[BITS(ABS_CNT)], key[BITS(KEY_CNT)];
    struct input_id id;
    struct input_absinfo ai;
    char nm[80];
    int fd, i;

    fd = open(file, O_RDONLY | O_NONBLOCK);
    if (fd < 0)
        return 0;
    memset(&id, 0, sizeof id);
    memset(rel, 0, sizeof rel);
    memset(abs_, 0, sizeof abs_);
    memset(key, 0, sizeof key);
    if (ioctl(fd, EVIOCGID, &id) < 0 ||
        (!any && !is_6dof(id.vendor, id.product))) {
        close(fd);
        return 0;
    }
    ioctl(fd, EVIOCGBIT(EV_REL, sizeof rel), rel);
    ioctl(fd, EVIOCGBIT(EV_ABS, sizeof abs_), abs_);
    ioctl(fd, EVIOCGBIT(EV_KEY, sizeof key), key);
    n->ev_rel = HAS(rel, REL_RZ) != 0;
    if (!n->ev_rel && !HAS(abs_, ABS_RZ)) {
        close(fd);
        return 0;
    }
    for (i = 0; i < 6 && !n->ev_rel; i++)
        if (ioctl(fd, EVIOCGABS(i), &ai) == 0) {
            n->ev_min[i] = ai.minimum;
            n->ev_max[i] = ai.maximum;
        }
    n->ev_base = 0;
    for (i = 0; i < KEY_CNT; i++)
        if (HAS(key, i)) {
            n->ev_base = i;
            break;
        }
    n->vid = id.vendor;
    n->pid = id.product;
    /* spacenavd: every USB device but the Plus XT, the SpaceMouse
       Classic and the Nulooq */
    n->ev_flip = !(id.vendor == 0x046d &&
                   (id.product == 0xc603 || id.product == 0xc606 ||
                    id.product == 0xc640));
    nm[0] = '\0';
    ioctl(fd, EVIOCGNAME(sizeof nm), nm);
    nm[sizeof nm - 1] = '\0';
    ed_snprintf(n->name, sizeof n->name, "%s, %s",
                nm[0] != '\0' ? nm : "6DOF device", file);
    n->fd = fd;
    pick_map(n);
    n->in = XtAppAddInput(n->app, n->fd, (XtPointer)XtInputReadMask,
                          evdev_input, (XtPointer)n);
    return 1;
}

static int open_evdev(ed_ndof *n, const char *path)
{
    char f[32];
    int i;

    if (path != NULL && path[0] == '/')
        return try_evdev(n, path, 1);
    for (i = 0; i < 64; i++) {
        ed_snprintf(f, sizeof f, "/dev/input/event%d", i);
        if (try_evdev(n, f, 0))
            return 1;
    }
    return 0;
}

#endif /* OC_LINUX */

/* ---- the device ----------------------------------------------------- */

static int try_way(ed_ndof *n, int way, const char *path, int asked)
{
    ED_UNUSED(path);            /* not every way needs them */
    ED_UNUSED(asked);
    n->way = way;
    switch (way) {
#ifdef ED_HAVE_SPNAV
    case ED_NDOF_SPNAV:
        return open_spnav(n, path);
#endif
#ifdef ED_HAVE_XI
    case ED_NDOF_XINPUT:
        return open_xinput(n, path, asked);
#endif
#ifdef OC_LINUX
    case ED_NDOF_EVDEV:
        return open_evdev(n, path);
#endif
    case ED_NDOF_MAGELLAN:
        return open_magellan(n);
    }
    return 0;
}

ed_ndof *ed_ndof_open(XtAppContext app, Display *dpy, Window shell,
                      Window view, int way, const char *path,
                      ed_ndof_motion_fn mfn, ed_ndof_button_fn bfn,
                      void *ctx, int verbose)
{
    ed_ndof *n;
    int ok;

    if (way == ED_NDOF_OFF)
        return NULL;
    n = (ed_ndof *)ed_calloc(1, sizeof *n);
    n->app = app;
    n->dpy = dpy;
    n->shell = shell;
    n->view = view;
    n->motion = mfn;
    n->button = bfn;
    n->ctx = ctx;
    n->verbose = verbose;
    n->fd = -1;
    if (way != ED_NDOF_AUTO) {
        ok = try_way(n, way, path, 1);
    } else {
        /* a path names something for one way only */
        ok = try_way(n, ED_NDOF_SPNAV, NULL, 0);
#ifndef OC_LINUX
        /* Linux's X servers make a pointer of the device too */
        if (!ok)
            ok = try_way(n, ED_NDOF_XINPUT, NULL, 0);
#endif
        if (!ok)
            ok = try_way(n, ED_NDOF_MAGELLAN, NULL, 0);
        if (!ok)
            ok = try_way(n, ED_NDOF_EVDEV, NULL, 0);
    }
    if (!ok) {
        if (verbose)
            fprintf(stderr, "etchdown: no 3D mouse (%s)\n",
                    ed_ndof_words[way]);
        ed_free(n);
        return NULL;
    }
    if (verbose)
        fprintf(stderr, "etchdown: 3D mouse: %s (usb %04x:%04x, %d buttons "
                "known)\n", n->name, n->vid, n->pid, n->nmap);
    return n;
}

void ed_ndof_close(ed_ndof *n)
{
    if (n == NULL)
        return;
#if defined(ED_HAVE_SPNAV) || defined(OC_LINUX)
    if (n->in != 0)
        XtRemoveInput(n->in);
    if (n->fd >= 0)
        close(n->fd);
#endif
#ifdef ED_HAVE_XI
    if (n->xdev != NULL)
        XCloseDevice(n->dpy, n->xdev);
#endif
    ed_free(n);
}

int ed_ndof_xevent(ed_ndof *n, XEvent *ev)
{
    if (n == NULL)
        return 0;
#ifdef ED_HAVE_XI
    if (xinput_event(n, ev))
        return 1;
#endif
    return magellan_event(n, ev);
}

const char *ed_ndof_name(const ed_ndof *n)
{
    return n != NULL ? n->name : "";
}
