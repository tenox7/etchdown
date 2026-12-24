/* tmain.c - runs every unit-test suite.  Exit status 0 = all passed. */
#include "ed_test.h"
#include "port/ed_port.h"

int ed_t_checks = 0;
int ed_t_fails = 0;

typedef struct {
    const char *name;
    void (*run)(void);
} suite;

static const suite suites[] = {
    { "port", t_port },
    { "math", t_math },
    { "view", t_view },
    { "scene", t_scene },
    { "geom", t_geom },
    { "doc", t_doc },
    { "vcb", t_vcb },
    { "bind", t_bind },
    { "tool", t_tool },
    { "model", t_model },
    { "group", t_group },
    { "icon", t_icon },
    { "soft", t_soft },
    { "paint", t_paint },
    { "bsp", t_bsp },
    { "gvframe", t_gvframe },
    { "gvinside", t_gvinside },
    { "io", t_io },
    { "solid", t_solid },
    { "print", t_print },
    { "csg", t_csg },
    { "csg2", t_csg2 },
    { "materials", t_materials },
    { "section", t_sect },
    { "text3d", t_text }
};

int main(void)
{
    int i, before;

    printf("edtest: etchdown %s, %s, long %d, pointer %d\n", ED_VERSION,
           ed_host_big_endian() ? "big-endian" : "little-endian",
           (int)sizeof(long), (int)sizeof(void *));
    for (i = 0; i < (int)ED_COUNT(suites); i++) {
        before = ed_t_fails;
        suites[i].run();
        printf("  %-8s %s\n", suites[i].name,
               ed_t_fails == before ? "ok" : "FAILED");
    }
    printf("edtest: %d checks, %d failed\n", ed_t_checks, ed_t_fails);
    return ed_t_fails == 0 ? 0 : 1;
}
