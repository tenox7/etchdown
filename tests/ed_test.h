/*
 * ed_test.h - a minimal unit-test harness with no dependencies.
 * Each suite is a void function listed in tmain.c.
 */
#ifndef ED_TEST_H
#define ED_TEST_H

#include <stdio.h>
#include <string.h>
#include <math.h>

/* a double quote, for strings inside ED_CHECK: old MIPS cc (IRIX 5,
   OSF/1) makes bad text of \" in a macro argument for #c */
#define ED_Q "\""

extern int ed_t_checks;
extern int ed_t_fails;

#define ED_CHECK(c) \
    do { \
        ed_t_checks++; \
        if (!(c)) { \
            ed_t_fails++; \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
        } \
    } while (0)

#define ED_CHECK_STR(got, want) \
    do { \
        ed_t_checks++; \
        if (strcmp((got), (want)) != 0) { \
            ed_t_fails++; \
            printf("FAIL %s:%d: got \"%s\", want \"%s\"\n", \
                   __FILE__, __LINE__, (got), (want)); \
        } \
    } while (0)

#define ED_CHECK_NEAR(got, want, eps) \
    do { \
        ed_t_checks++; \
        if (fabs((double)(got) - (double)(want)) > (eps)) { \
            ed_t_fails++; \
            printf("FAIL %s:%d: got %g, want %g\n", \
                   __FILE__, __LINE__, (double)(got), (double)(want)); \
        } \
    } while (0)

void t_port(void);
void t_math(void);
void t_view(void);
void t_scene(void);
void t_geom(void);
void t_doc(void);
void t_vcb(void);
void t_bind(void);
void t_tool(void);
void t_model(void);
void t_group(void);
void t_icon(void);
void t_soft(void);
void t_paint(void);
void t_bsp(void);
void t_gvframe(void);
void t_gvinside(void);
void t_io(void);
void t_solid(void);
void t_print(void);
void t_csg(void);
void t_csg2(void);
void t_materials(void);
void t_sect(void);
void t_text(void);

#endif
