/*
 * main.c - EtchDown entry point and command line.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#include "ui/app.h"
#include "ui/probe.h"
#include "ui/speed.h"
#include "render/r_ogl.h"
#include "render/testscn.h"

static void usage(void)
{
    /* two strings: C89 compilers need only take 509 characters */
    printf("usage: etchdown [options] [X toolkit options] [model.etd]\n"
           "  -import <file>  import an STL, OBJ or 3MF file (again for\n"
           "                  more files)\n"
           "  -scene <name>   test scene: cube, stairs, stress, house,\n"
           "                  village, castle, chess, vase or gears\n"
           "  -units <u>      display units: mm cm m in ft\n"
           "  -validate       check the whole model after every change\n"
           "  -spin           start with the scene spinning\n"
           "  -fps <secs>     spin, print the frame rate after secs, quit\n");
    printf("  -mono           draw in black and white only\n"
           "  -gl, -nogl      faces drawn by OpenGL, IRIS GL or XGL, or "
           "not\n"
           "  -irisgl, -xgl   by IRIS GL (IBM GL) or Sun's XGL, where "
           "OpenGL is\n"
           "                  there too\n"
           "  -pex, -nopex    faces drawn by PEX, or not\n"
           "  -phigs, -nophigs  faces drawn by HP-PHIGS, or not; the\n"
           "                  default: what a test at the first start\n"
           "                  found fastest\n"
           "  -speedtest      test that again\n");
    printf("  -bigpanels      panels open large: for a window manager\n"
           "                  that cannot size them (ratpoison)\n"
           "  -probe          report display, visuals, extensions, input\n"
           "  -visual <id>    viewport visual: \"default\" or an id (0x23)\n"
           "  -v              verbose: print the visual and the scene\n"
           "  -version        print the version\n"
           "X toolkit options such as -display, -geometry and -xrm work.\n");
}

int main(int argc, char **argv)
{
    ed_app app;
    const char *display_name = NULL;
    int i, j, probe = 0;

    /* a test process of the speed test: nothing else */
    if (argc == 5 && strcmp(argv[1], "-speedchild") == 0)
        return ed_speed_child(argv[4], argv[2]);

    memset(&app, 0, sizeof app);
    app.prog = argv[0];
    /* the command line as it came (the strings stay) */
    app.argv0 = (char **)ed_malloc(((size_t)argc + 1) * sizeof *app.argv0);
    for (i = 0; i < argc; i++)
        app.argv0[i] = argv[i];
    app.argv0[argc] = NULL;
    app.argc0 = argc;
    app.pex = -1;               /* the usePex resource decides */
    app.ogl = -1;               /* ... and useOpenGL */
    app.phigs = -1;             /* ... and usePhigs */

    /* Take out EtchDown's own options; Xt parses what is left. */
    for (i = 1, j = 1; i < argc; i++) {
        if (strcmp(argv[i], "-probe") == 0) {
            probe = 1;
        } else if (strcmp(argv[i], "-visual") == 0 && i + 1 < argc) {
            app.visual_req = argv[++i];
        } else if (strcmp(argv[i], "-scene") == 0 && i + 1 < argc) {
            app.scene = argv[++i];
        } else if (strcmp(argv[i], "-spin") == 0) {
            app.spin = 1;
        } else if (strcmp(argv[i], "-nospin") == 0) {
            app.spin = 0;               /* the default since Phase 1 */
        } else if (strcmp(argv[i], "-fps") == 0 && i + 1 < argc) {
            app.fps_secs = atof(argv[++i]);
            if (app.fps_secs <= 0.0)
                app.fps_secs = 5.0;
        } else if (strcmp(argv[i], "-mono") == 0) {
            app.mono = 1;
        } else if (strcmp(argv[i], "-bigpanels") == 0) {
            app.big = 1;
        } else if (strcmp(argv[i], "-pex") == 0) {
            app.pex = ED_HW_ON;
        } else if (strcmp(argv[i], "-nopex") == 0) {
            app.pex = ED_HW_OFF;
        } else if (strcmp(argv[i], "-phigs") == 0) {
            app.phigs = ED_HW_ON;
        } else if (strcmp(argv[i], "-nophigs") == 0) {
            app.phigs = ED_HW_OFF;
        } else if (strcmp(argv[i], "-speedtest") == 0) {
            app.speedtest = 1;
        } else if (strcmp(argv[i], "-dl") == 0 && i + 1 < argc) {
            app.dl = argv[++i];         /* (from ed_speed_settle) */
        } else if (strcmp(argv[i], "-gl") == 0) {
            app.ogl = ED_HW_ON;
        } else if (strcmp(argv[i], "-nogl") == 0) {
            app.ogl = ED_HW_OFF;
        } else if (strcmp(argv[i], "-irisgl") == 0 ||
                   strcmp(argv[i], "-xgl") == 0) {
            app.ogl = ED_HW_ON;
            ed_og_prefer(1);
        } else if (strcmp(argv[i], "-units") == 0 && i + 1 < argc) {
            app.units = argv[++i];
        } else if (strcmp(argv[i], "-import") == 0 && i + 1 < argc) {
            if (app.imports == NULL)
                app.imports = (char **)ed_malloc((size_t)argc *
                                                 sizeof(char *));
            app.imports[app.nimports++] = argv[++i];
        } else if (strcmp(argv[i], "-validate") == 0) {
            app.checks = 1;
        } else if (strcmp(argv[i], "-v") == 0) {
            app.verbose = 1;
        } else if (strcmp(argv[i], "-version") == 0) {
            printf("etchdown %s\n", ED_VERSION);
            return 0;
        } else if (strcmp(argv[i], "-help") == 0 ||
                   strcmp(argv[i], "-h") == 0) {
            usage();
            return 0;
        } else {
            if (strcmp(argv[i], "-display") == 0 && i + 1 < argc)
                display_name = argv[i + 1];
            argv[j++] = argv[i];
        }
    }
    argv[j] = NULL;
    argc = j;

    if (probe)
        return ed_probe(display_name, app.visual_req);
    if (app.scene != NULL) {
        for (i = 0; ed_ts_names[i] != NULL; i++)
            if (ed_strcasecmp(app.scene, ed_ts_names[i]) == 0)
                break;
        if (ed_ts_names[i] == NULL) {
            char names[200];

            ed_ts_list(names, sizeof names);
            ed_warn("unknown scene %s (%s)", app.scene, names);
            return 1;
        }
    }

    ed_speed_early(&app);
    if (!ed_app_init(&app, &argc, argv))
        return 1;
    if (argc > 1 && argv[1][0] != '-') {
        app.open = argv[1];     /* etchdown bracket.etd */
        argv[1] = argv[--argc];
    }
    if (argc > 1) {
        /* Xt took its own options out; what is left is not ours either. */
        ed_warn("unknown option %s (try -help)", argv[1]);
        ed_app_close(&app);
        return 1;
    }
    /* work a crash left comes first (not in the timing runs, which
       must not wait for an answer); else the file named */
    if (app.fps_secs <= 0.0 && ed_file_recover(&app)) {
        app.open = NULL;
    } else if (app.open != NULL) {
        /* a new name starts an empty model by that name, as vi does */
        if (ed_file_exists(app.open))
            ed_file_open_path(&app, app.open);
        else
            ed_strlcpy(app.path, app.open, sizeof app.path);
    }
    for (i = 0; i < app.nimports; i++)
        ed_file_import_path(&app, app.imports[i]);
    ed_menus_refresh(&app);
    ed_autosave_start(&app);
    ed_app_run(&app);
    ed_app_close(&app);
    ed_free(app.imports);
    return 0;
}
