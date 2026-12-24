/* t_text.c - 3D Text: every glyph's outline, and the text as solids. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ed_test.h"
#include "doc/model.h"
#include "geom/text3d.h"
#include "geom/solid.h"

/* the area in the loops of o: holes turn the other way and take
   theirs off */
static double area(const ed_t3 *o)
{
    double a = 0.0;
    int l, j, k, at = 0;

    for (l = 0; l < o->nl; at += o->len[l], l++)
        for (j = 0; j < o->len[l]; j++) {
            k = (j + 1) % o->len[l];
            a += o->p[at + j].x * o->p[at + k].y -
                 o->p[at + k].x * o->p[at + j].y;
        }
    return 0.5 * a;
}

static int nloops(const char *text)
{
    ed_t3 o;
    int n;

    memset(&o, 0, sizeof o);
    ed_t3_loops(text, 6.0, &o);
    n = o.nl;
    ed_t3_free(&o);
    return n;
}

static void t_outlines(void)
{
    ed_t3 o;
    char s[2];
    int ch, l, j, at, bad = 0, thin = 0, out = 0, twice = 0;

    memset(&o, 0, sizeof o);
    s[1] = '\0';
    /* a capital 6 mm high: a grid step is 1 mm */
    for (ch = 33; ch < 127; ch++) {
        s[0] = (char)ch;
        ed_t3_loops(s, 6.0, &o);
        if (o.nl < 1 || !(area(&o) > 0.3)) {
            printf("  glyph %c: %d loops, area %g\n", ch, o.nl, area(&o));
            bad++;
        }
        for (at = 0, l = 0; l < o.nl; at += o.len[l], l++) {
            thin += o.len[l] < 3;
            for (j = 0; j < o.len[l]; j++) {
                out += o.p[at + j].x < -0.6 || o.p[at + j].x > 4.6 ||
                       o.p[at + j].y < -2.6 || o.p[at + j].y > 7.6 ||
                       o.p[at + j].z != 0.0;
                twice += ed_v3_dist(o.p[at + j],
                                    o.p[at + (j + 1) % o.len[l]]) < 1e-9;
            }
        }
    }
    ED_CHECK(bad == 0);
    ED_CHECK(thin == 0 && out == 0 && twice == 0);
    ed_t3_free(&o);
    /* letters with holes, a letter of two pieces, none */
    ED_CHECK(nloops("I") == 1 && nloops("O") == 2 && nloops("B") == 3 &&
             nloops("i") == 2 && nloops("8") == 3);
    ED_CHECK(nloops(" ") == 0 && nloops("") == 0 && nloops(NULL) == 0);
    /* a character that is not ASCII is a question mark */
    ED_CHECK(nloops("\344") == nloops("?"));
    /* a pen stroke 6 long: its width times its length, about */
    memset(&o, 0, sizeof o);
    ed_t3_loops("l", 6.0, &o);
    ED_CHECK(o.nl == 1);
    ED_CHECK(area(&o) > 0.8 * 6.0 && area(&o) < 1.0 * 7.0);
    /* the second glyph stands beside the first; twice the size is
       four times the area */
    ed_t3_loops("ll", 6.0, &o);
    ED_CHECK(o.nl == 2 && o.p[o.len[0]].x > o.p[0].x + 3.0);
    ed_t3_loops("O", 6.0, &o);
    l = (int)(1000.0 * area(&o));
    ed_t3_loops("O", 12.0, &o);
    ED_CHECK_NEAR(1000.0 * area(&o), 4.0 * l, 8.0);
    ed_t3_free(&o);
}

static int valid(ed_eset *s)
{
    char msg[200];

    if (ed_g_validate(s, msg, sizeof msg)) {
        printf("  invalid: %s\n", msg);
        return 0;
    }
    return 1;
}

static void t_solids(void)
{
    static ed_eset s;           /* (static: not on the stack) */
    static ed_model t;
    ed_sreport r;
    ed_t3 o;
    char one[2];
    int ch, bad = 0;
    double a;

    /* every glyph is a solid of its outline's area times the depth */
    one[1] = '\0';
    memset(&o, 0, sizeof o);
    memset(&r, 0, sizeof r);
    for (ch = 33; ch < 127; ch++) {
        one[0] = (char)ch;
        ed_g_init(&s, 0.0);
        ed_t3_loops(one, 10.0, &o);
        a = area(&o);
        if (ed_g_text3d(&s, one, 10.0, 2.0) != ED_G_OK ||
            ed_g_validate(&s, NULL, 0)) {
            printf("  glyph %c: no solid\n", ch);
            bad++;
        } else {
            ed_sd_check(&s, &r);
            if (!r.solid || fabs(r.vol - 2.0 * a) > 1e-6 * a) {
                printf("  glyph %c: solid %d, volume %g, not %g\n", ch,
                       r.solid, r.vol, 2.0 * a);
                bad++;
            }
        }
        ed_g_free(&s);
    }
    ED_CHECK(bad == 0);
    /* a line of text */
    ed_g_init(&s, 0.0);
    ed_t3_loops("EtchDown 0.13 (R&D)", 8.0, &o);
    a = area(&o);
    ED_CHECK(ed_g_text3d(&s, "EtchDown 0.13 (R&D)", 8.0, 1.5) == ED_G_OK);
    ED_CHECK(valid(&s));
    ed_sd_check(&s, &r);
    ED_CHECK(r.solid && r.shells == 17);    /* i and the dot: 2 */
    ED_CHECK_NEAR(r.vol, 1.5 * a, 1e-6 * a);
    ed_g_free(&s);
    /* flat: a face a piece */
    ed_g_init(&s, 0.0);
    ED_CHECK(ed_g_text3d(&s, "Bio", 8.0, 0.0) == ED_G_OK);
    ED_CHECK(valid(&s) && ed_g_count(&s, ED_GF) == 4);
    ed_g_free(&s);
    /* nothing to draw */
    ed_g_init(&s, 0.0);
    ED_CHECK(ed_g_text3d(&s, "   ", 8.0, 1.0) == ED_G_SHORT);
    ED_CHECK(ed_g_text3d(&s, "A", 0.0, 1.0) == ED_G_SHORT);
    ED_CHECK(ed_g_text3d(&s, "A", 8.0, -1.0) == ED_G_SHORT);
    ED_CHECK(ed_g_count(&s, ED_GV) == 0);
    ed_g_free(&s);
    ed_sd_free(&r);
    ed_t3_free(&o);
    /* as a model to place: one group */
    ed_md_init(&t);
    ED_CHECK(ed_md_text3d(&t, "Ab", 10.0, 2.0) == ED_G_OK);
    ED_CHECK(t.nsets == 2 && ed_g_count(&t.s, ED_GI) == 1 &&
             ed_g_count(&t.s, ED_GF) == 0 && valid(t.sets[1]));
    ED_CHECK(ed_md_text3d(&t, "", 10.0, 2.0) == ED_G_SHORT);
    ED_CHECK(t.nsets == 1 && ed_g_count(&t.s, ED_GI) == 0);
    ed_md_free(&t);
}

void t_text(void)
{
    t_outlines();
    t_solids();
}
