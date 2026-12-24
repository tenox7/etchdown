/* icon.c - the command icons and a small XPM reader (see icon.h). */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "port/ed_port.h"
#include "cmd/icon.h"

#include "ui/icons/arc.xpm"
#include "ui/icons/arcc.xpm"
#include "ui/icons/arc3.xpm"
#include "ui/icons/back.xpm"
#include "ui/icons/circle.xpm"
#include "ui/icons/eraser.xpm"
#include "ui/icons/front.xpm"
#include "ui/icons/group.xpm"
#include "ui/icons/iso.xpm"
#include "ui/icons/left.xpm"
#include "ui/icons/line.xpm"
#include "ui/icons/move.xpm"
#include "ui/icons/offset.xpm"
#include "ui/icons/orbit.xpm"
#include "ui/icons/pan.xpm"
#include "ui/icons/polygon.xpm"
#include "ui/icons/previous.xpm"
#include "ui/icons/protract.xpm"
#include "ui/icons/dimens.xpm"
#include "ui/icons/section.xpm"
#include "ui/icons/pushpull.xpm"
#include "ui/icons/rect.xpm"
#include "ui/icons/right.xpm"
#include "ui/icons/rotate.xpm"
#include "ui/icons/scale.xpm"
#include "ui/icons/select.xpm"
#include "ui/icons/tape.xpm"
#include "ui/icons/top.xpm"
#include "ui/icons/zoom.xpm"
#include "ui/icons/zoomext.xpm"
#include "ui/icons/zoomwin.xpm"
#include "ui/icons/wire.xpm"
#include "ui/icons/hidden.xpm"
#include "ui/icons/shaded.xpm"
#include "ui/icons/mono.xpm"
#include "ui/icons/xray.xpm"
#include "ui/icons/bucket.xpm"
#include "ui/icons/new.xpm"
#include "ui/icons/open.xpm"
#include "ui/icons/save.xpm"
#include "ui/icons/cut.xpm"
#include "ui/icons/copy.xpm"
#include "ui/icons/paste.xpm"
#include "ui/icons/erase.xpm"
#include "ui/icons/undo.xpm"
#include "ui/icons/redo.xpm"
#include "ui/icons/parallel.xpm"
#include "ui/icons/persp.xpm"

typedef struct {
    const char        *name;    /* the command */
    const char *const *xpm;
} entry;

static const entry icons[] = {
    { "select", select_xpm }, { "eraser", eraser_xpm },
    { "line", line_xpm }, { "arc", arc_xpm },
    { "arcCenter", arcc_xpm }, { "arc3", arc3_xpm },
    { "rectangle", rect_xpm }, { "circle", circle_xpm },
    { "polygon", polygon_xpm }, { "pushpull", pushpull_xpm },
    { "offset", offset_xpm }, { "move", move_xpm },
    { "rotate", rotate_xpm }, { "scale", scale_xpm },
    { "tape", tape_xpm }, { "protractor", protract_xpm },
    { "dimension", dimens_xpm }, { "sectionPlane", section_xpm },
    { "makeGroup", group_xpm }, { "orbit", orbit_xpm },
    { "pan", pan_xpm }, { "zoom", zoom_xpm },
    { "zoomWindow", zoomwin_xpm }, { "zoomExtents", zoomext_xpm },
    { "previous", previous_xpm }, { "iso", iso_xpm },
    { "top", top_xpm }, { "front", front_xpm }, { "right", right_xpm },
    { "back", back_xpm }, { "left", left_xpm },
    { "wireframe", wire_xpm }, { "hiddenLine", hidden_xpm },
    { "shaded", shaded_xpm }, { "monochrome", mono_xpm },
    { "xray", xray_xpm }, { "paintBucket", bucket_xpm },
    { "new", new_xpm }, { "open", open_xpm }, { "save", save_xpm },
    { "cut", cut_xpm }, { "copy", copy_xpm }, { "paste", paste_xpm },
    { "erase", erase_xpm }, { "undo", undo_xpm }, { "redo", redo_xpm },
    { "parallel", parallel_xpm }, { "perspective", persp_xpm }
};

const char *const *ed_icon_data(const char *name)
{
    int i;

    for (i = 0; i < (int)ED_COUNT(icons); i++)
        if (strcmp(icons[i].name, name) == 0)
            return icons[i].xpm;
    return NULL;
}

int ed_icon_count(void)
{
    return (int)ED_COUNT(icons);
}

const char *ed_icon_name(int i)
{
    return i >= 0 && i < (int)ED_COUNT(icons) ? icons[i].name : NULL;
}

/* ---- the reader ------------------------------------------------------ */

static int same(const char *a, const char *b, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++)
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return 0;
    return b[n] == '\0';
}

static int hexv(int c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c = tolower(c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* a color value of n characters at s */
static int color(const char *s, size_t n, unsigned long *rgb, int *none)
{
    unsigned long v[3];
    size_t i, k;
    int d;

    *none = 0;
    *rgb = 0;
    if (same(s, "none", n)) {
        *none = 1;
        return 1;
    }
    if (same(s, "black", n))
        return 1;
    if (same(s, "white", n)) {
        *rgb = 0xFFFFFFUL;
        return 1;
    }
    if (s[0] != '#' || (n - 1 != 3 && n - 1 != 6 && n - 1 != 12))
        return 0;
    k = (n - 1) / 3;            /* hex digits per channel */
    for (i = 0; i < 3; i++) {
        v[i] = 0;
        for (d = 0; d < (int)k; d++) {
            if (hexv((unsigned char)s[1 + i * k + d]) < 0)
                return 0;
            if (d < 2)          /* the top byte: 4-digit channels keep 2 */
                v[i] = v[i] * 16 + (unsigned long)hexv(
                       (unsigned char)s[1 + i * k + d]);
        }
        if (k == 1)
            v[i] *= 17;
    }
    *rgb = (v[0] << 16) | (v[1] << 8) | v[2];
    return 1;
}

/* the value after the c key (else m) in a color line's rest */
static int find_key(const char *s, unsigned long *rgb, int *none)
{
    const char *p, *tok, *val[2] = { NULL, NULL };
    size_t len[2] = { 0, 0 }, n;
    int k;

    for (p = s;;) {
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '\0')
            break;
        tok = p;
        while (*p != '\0' && *p != ' ' && *p != '\t')
            p++;
        n = (size_t)(p - tok);
        k = n == 1 && tok[0] == 'c' ? 0 : n == 1 && tok[0] == 'm' ? 1 : -1;
        while (*p == ' ' || *p == '\t')
            p++;
        tok = p;
        while (*p != '\0' && *p != ' ' && *p != '\t')
            p++;
        if (k >= 0 && p > tok) {
            val[k] = tok;
            len[k] = (size_t)(p - tok);
        }
    }
    for (k = 0; k < 2; k++)
        if (val[k] != NULL)
            return color(val[k], len[k], rgb, none);
    return 0;
}

int ed_icon_parse(const char *const *xpm, ed_icon *ic)
{
    char key[ED_ICON_MAXC][2];
    const char *s;
    int w, h, nc, cpp, i, x, y, none;

    memset(ic, 0, sizeof *ic);
    if (xpm == NULL || xpm[0] == NULL ||
        sscanf(xpm[0], "%d %d %d %d", &w, &h, &nc, &cpp) != 4 ||
        w <= 0 || h <= 0 || w > 256 || h > 256 || nc <= 0 ||
        nc > ED_ICON_MAXC || cpp < 1 || cpp > 2)
        return 0;
    for (i = 0; i < nc; i++) {
        s = xpm[1 + i];
        if (s == NULL || (int)strlen(s) < cpp)
            return 0;
        key[i][0] = s[0];
        key[i][1] = cpp == 2 ? s[1] : '\0';
        if (!find_key(s + cpp, &ic->rgb[i], &none))
            return 0;
        ic->none[i] = (unsigned char)none;
    }
    ic->px = (unsigned char *)ed_malloc((size_t)w * (size_t)h);
    for (y = 0; y < h; y++) {
        s = xpm[1 + nc + y];
        if (s == NULL || (int)strlen(s) < w * cpp)
            break;
        for (x = 0; x < w; x++, s += cpp) {
            for (i = 0; i < nc; i++)
                if (key[i][0] == s[0] && (cpp == 1 || key[i][1] == s[1]))
                    break;
            if (i == nc)
                break;
            ic->px[y * w + x] = (unsigned char)i;
        }
        if (x < w)
            break;
    }
    if (y < h) {
        ed_icon_free(ic);
        return 0;
    }
    ic->w = w;
    ic->h = h;
    ic->ncol = nc;
    return 1;
}

void ed_icon_free(ed_icon *ic)
{
    ed_free(ic->px);
    memset(ic, 0, sizeof *ic);
}

int ed_icon_luma(unsigned long rgb)
{
    return (int)((299UL * ((rgb >> 16) & 0xFF) + 587UL * ((rgb >> 8) & 0xFF)
                  + 114UL * (rgb & 0xFF)) / 1000UL);
}
