/*
 * files.c - File > New, Open, Save, Save As, Export, and the questions
 * around them (UX_SPEC 10): "Save changes?" before the model goes,
 * "Replace?" before a file does.  The model is unsaved while its undo
 * state (ed_un_state) differs from the one it had when saved; the title
 * bar then shows a mark.
 *
 * Every dialog here is modal and waits for its answer.  The viewport is
 * not a widget, so while one waits its expose events are routed here
 * and its input is dropped.
 *
 * The autosave (io/autosave.h): a timer writes the model while it has
 * changes not saved; saving, New, Open and a normal end take the file
 * away.  At the start, what a crash or kill left is offered back.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <Xm/Xm.h>
#include <Xm/MessageB.h>
#include <Xm/FileSB.h>
#include <Xm/PushB.h>
#include <Xm/Text.h>
#include <Xm/ToggleB.h>
#include "port/ed_port.h"
#include "io/etd.h"
#include "io/export.h"
#include "io/autosave.h"
#include "io/stlin.h"
#include "io/meshin.h"
#include "ui/app.h"
#include "ui/viewport.h"

#define RES(a, k) ((a)->res.fs[k])

/* ---- waiting for an answer -------------------------------------------- */

static int answer;

static void wait_answer(ed_app *a)
{
    XEvent ev;

    while (answer == 0) {
        XtAppNextEvent(a->ctx, &ev);
        ed_app_modal_event(a, &ev, 0);
    }
}

static void answer_cb(Widget w, XtPointer client, XtPointer call)
{
    ED_UNUSED(w);
    ED_UNUSED(call);
    answer = (int)(long)client;
}

static void set_message(Widget dlg, const char *text)
{
    XmString xs = XmStringCreateLtoR((char *)text, XmFONTLIST_DEFAULT_TAG);
    Arg args[1];

    XtSetArg(args[0], XmNmessageString, xs);
    XtSetValues(dlg, args, 1);
    XmStringFree(xs);
}

static Widget modal(ed_app *a, const char *name,
                    Widget (*make)(Widget, String, ArgList, Cardinal))
{
    Widget dlg;
    Arg args[1];

    XtSetArg(args[0], XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL);
    dlg = make(a->top, (String)name, args, 1);
    XtAddCallback(dlg, XmNokCallback, answer_cb, (XtPointer)1L);
    XtAddCallback(dlg, XmNcancelCallback, answer_cb, (XtPointer)3L);
    XtUnmanageChild(XmMessageBoxGetChild(dlg, XmDIALOG_HELP_BUTTON));
    return dlg;
}

/* An error (kind 0), a warning (1) or a note (2), with OK. */
static void tell(ed_app *a, int kind, const char *text)
{
    static Widget dl[3];
    static const char *const nm[3] = { "fileError", "fileWarning",
                                       "fileNote" };
    Widget *d = &dl[kind];

    if (*d == NULL) {
        *d = modal(a, nm[kind], kind == 0 ? XmCreateErrorDialog :
                   kind == 1 ? XmCreateWarningDialog :
                   XmCreateInformationDialog);
        XtUnmanageChild(XmMessageBoxGetChild(*d, XmDIALOG_CANCEL_BUTTON));
    }
    set_message(*d, text);
    answer = 0;
    XtManageChild(*d);
    wait_answer(a);
    XtUnmanageChild(*d);
}

/* Yes or no: 1 yes. */
static int yes_no(ed_app *a, const char *text)
{
    static Widget dlg;

    if (dlg == NULL)
        dlg = modal(a, "replace", XmCreateQuestionDialog);
    set_message(dlg, text);
    answer = 0;
    XtManageChild(dlg);
    wait_answer(a);
    XtUnmanageChild(dlg);
    return answer == 1;
}

/* The print check's problems as a message: a line a kind. */
static void print_problems(ed_app *a, const ed_pcheck *r, char *msg,
                           size_t size)
{
    char list[1200], one[200], num[32];
    int k;

    list[0] = '\0';
    for (k = 0; k < ED_PC_KINDS; k++) {
        if (r->n[k] == 0)
            continue;
        ed_snprintf(num, sizeof num, "%d", r->n[k]);
        ed_snprintf(one, sizeof one, RES(a, ED_FS_PC_KIND + k), num);
        ed_strlcpy(list + strlen(list), "  ", sizeof list - strlen(list));
        ed_strlcpy(list + strlen(list), one, sizeof list - strlen(list));
        ed_strlcpy(list + strlen(list), "\n", sizeof list - strlen(list));
    }
    ed_snprintf(msg, size, RES(a, ED_FS_PC_ASK), list);
}

/* The print check's problems (UX_SPEC 11, Print check): 1 to export
   anyway, 0 to cancel, which is the default. */
static int print_anyway(ed_app *a, const ed_pcheck *r)
{
    static Widget dlg;
    XmString xs;
    Arg args[2];
    char msg[1600];

    if (dlg == NULL) {
        dlg = modal(a, "printCheck", XmCreateWarningDialog);
        xs = XmStringCreateLocalized(RES(a, ED_FS_PC_ANYWAY));
        XtSetArg(args[0], XmNokLabelString, xs);
        XtSetArg(args[1], XmNdefaultButtonType, XmDIALOG_CANCEL_BUTTON);
        XtSetValues(dlg, args, 2);
        XmStringFree(xs);
    }
    print_problems(a, r, msg, sizeof msg);
    set_message(dlg, msg);
    answer = 0;
    XtManageChild(dlg);
    wait_answer(a);
    XtUnmanageChild(dlg);
    return answer == 1;
}

/* Save, Don't Save or Cancel: 1, 2, 0. */
static int save_dont_cancel(ed_app *a, const char *text)
{
    static Widget dlg;
    Widget b;
    XmString xs;
    Arg args[1];

    if (dlg == NULL) {
        dlg = modal(a, "saveChanges", XmCreateWarningDialog);
        xs = XmStringCreateLocalized(RES(a, ED_FS_SAVE));
        XtSetArg(args[0], XmNokLabelString, xs);
        XtSetValues(dlg, args, 1);
        XmStringFree(xs);
        /* a child after OK: Motif 1.2 puts it between OK and Cancel */
        xs = XmStringCreateLocalized(RES(a, ED_FS_DONT_SAVE));
        XtSetArg(args[0], XmNlabelString, xs);
        b = XmCreatePushButton(dlg, "dontSave", args, 1);
        XmStringFree(xs);
        XtAddCallback(b, XmNactivateCallback, answer_cb, (XtPointer)2L);
        XtManageChild(b);
    }
    set_message(dlg, text);
    answer = 0;
    XtManageChild(dlg);
    wait_answer(a);
    XtUnmanageChild(dlg);
    return answer == 3 ? 0 : answer;
}

/* Recover or Discard: 1 recover. */
static int recover_discard(ed_app *a, const char *text)
{
    static Widget dlg;
    XmString y, n;
    Arg args[2];

    if (dlg == NULL) {
        dlg = modal(a, "recover", XmCreateQuestionDialog);
        y = XmStringCreateLocalized(RES(a, ED_FS_RECOVER_YES));
        n = XmStringCreateLocalized(RES(a, ED_FS_RECOVER_NO));
        XtSetArg(args[0], XmNokLabelString, y);
        XtSetArg(args[1], XmNcancelLabelString, n);
        XtSetValues(dlg, args, 2);
        XmStringFree(y);
        XmStringFree(n);
    }
    set_message(dlg, text);
    answer = 0;
    XtManageChild(dlg);
    wait_answer(a);
    XtUnmanageChild(dlg);
    return answer == 1;
}

/* Import as Mesh or Cancel: 1 as a mesh. */
static int mesh_cancel(ed_app *a, const char *text)
{
    static Widget dlg;
    XmString y, n;
    Arg args[2];

    if (dlg == NULL) {
        dlg = modal(a, "importMesh", XmCreateQuestionDialog);
        y = XmStringCreateLocalized(RES(a, ED_FS_MESH_YES));
        n = XmStringCreateLocalized(RES(a, ED_FS_MESH_NO));
        XtSetArg(args[0], XmNokLabelString, y);
        XtSetArg(args[1], XmNcancelLabelString, n);
        XtSetValues(dlg, args, 2);
        XmStringFree(y);
        XmStringFree(n);
    }
    set_message(dlg, text);
    answer = 0;
    XtManageChild(dlg);
    wait_answer(a);
    XtUnmanageChild(dlg);
    return answer == 1;
}

/* ---- choosing a file -------------------------------------------------- */

static char chosen[1024], last_dir[1024];

static void file_ok_cb(Widget w, XtPointer client, XtPointer call)
{
    XmFileSelectionBoxCallbackStruct *cb =
        (XmFileSelectionBoxCallbackStruct *)call;
    char *t = NULL;

    ED_UNUSED(w);
    ED_UNUSED(client);
    chosen[0] = '\0';
    if (XmStringGetLtoR(cb->value, XmFONTLIST_DEFAULT_TAG, &t) &&
        t != NULL) {
        ed_strlcpy(chosen, t, sizeof chosen);
        XtFree(t);
    }
    answer = 1;
}

/* A file name from the file dialog: title (ED_FS_T_*), files *ext,
   offered name (may be NULL); in dir (may be "", the last one).  1:
   chosen, into out. */
/* sel (may be NULL): the "Export only the selection" box, in and out */
static int choose(ed_app *a, int title, const char *ext, const char *name,
                  const char *dir, char *out, size_t n, int *sel)
{
    static Widget dlg, seltog;
    XmString xs;
    Arg args[3];
    char mask[1100];
    Widget text;

    if (dlg == NULL) {
        XtSetArg(args[0], XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL);
        dlg = XmCreateFileSelectionDialog(a->top, "files", args, 1);
        XtAddCallback(dlg, XmNokCallback, file_ok_cb, NULL);
        XtAddCallback(dlg, XmNcancelCallback, answer_cb, (XtPointer)3L);
        XtUnmanageChild(XmFileSelectionBoxGetChild(dlg,
                                                   XmDIALOG_HELP_BUTTON));
        /* the work area: one extra child (Motif 1.2) */
        seltog = XmCreateToggleButton(dlg, "selectionOnly", NULL, 0);
    }
    if (sel != NULL) {
        XmToggleButtonSetState(seltog, *sel ? True : False, False);
        XtManageChild(seltog);
    } else {
        XtUnmanageChild(seltog);
    }
    xs = XmStringCreateLocalized(RES(a, title));
    XtSetArg(args[0], XmNdialogTitle, xs);
    XtSetValues(dlg, args, 1);
    XmStringFree(xs);
    /* no folder given: the one the dialog was last in */
    if (dir == NULL || dir[0] == '\0') {
        XmString ds = NULL;
        char *d = NULL;

        XtSetArg(args[0], XmNdirectory, &ds);
        XtGetValues(dlg, args, 1);
        if (ds != NULL && XmStringGetLtoR(ds, XmFONTLIST_DEFAULT_TAG, &d) &&
            d != NULL) {
            ed_strlcpy(last_dir, d, sizeof last_dir);
            XtFree(d);
            dir = last_dir;
        }
        if (ds != NULL)
            XmStringFree(ds);
    }
    /* the folder, then the files *ext in it */
    if (dir != NULL && dir[0] != '\0')
        ed_snprintf(mask, sizeof mask, "%s*%s", dir, ext);
    else
        ed_snprintf(mask, sizeof mask, "*%s", ext);
    xs = XmStringCreateLocalized(mask);
    XmFileSelectionDoSearch(dlg, xs);
    XmStringFree(xs);
    text = XmFileSelectionBoxGetChild(dlg, XmDIALOG_TEXT);
    if (name != NULL && text != NULL) {
        char *d = XmTextGetString(text), full[1100];

        /* the text holds the folder after a search */
        ed_snprintf(full, sizeof full, "%s%s", d != NULL ? d : "", name);
        XmTextSetString(text, full);
        XmTextSetInsertionPosition(text, (XmTextPosition)strlen(full));
        if (d != NULL)
            XtFree(d);
    }
    answer = 0;
    ed_app_panel_size(a, dlg, 1);
    XtManageChild(dlg);
    wait_answer(a);
    XtUnmanageChild(dlg);
    if (sel != NULL)
        *sel = XmToggleButtonGetState(seltog) ? 1 : 0;
    if (answer != 1 || chosen[0] == '\0' ||
        chosen[strlen(chosen) - 1] == '/')
        return 0;
    ed_strlcpy(out, chosen, n);
    return 1;
}

/* path ends in ext (any case), else gets it */
static void with_ext(char *path, size_t n, const char *ext)
{
    size_t l = strlen(path), e = strlen(ext);

    if (l < e || ed_strcasecmp(path + l - e, ext) != 0)
        ed_strlcpy(path + l, ext, n - l);
}

/* the folder of path, with its '/'; "" for none */
static void dir_of(const char *path, char *out, size_t n)
{
    size_t k = (size_t)(ed_basename(path) - path);

    if (k >= n)
        k = n - 1;
    memcpy(out, path, k);
    out[k] = '\0';
}

/* the model's name with another extension: "bracket.stl" */
static void name_as(ed_app *a, const char *ext, char *out, size_t n)
{
    char *dot;

    ed_strlcpy(out, a->path[0] ? ed_basename(a->path) :
               RES(a, ED_FS_UNTITLED), n);
    dot = strrchr(out, '.');
    if (dot != NULL && dot != out)
        *dot = '\0';
    with_ext(out, n, ext);
}

/* the name fits the file system (14 characters on old ones), and an
   existing other file may go: 1 */
static int may_write(ed_app *a, const char *path, int same)
{
    char msg[1300], num[32];
    long max = ed_name_max(path);
    const char *base = ed_basename(path);

    if (max > 0 && (long)strlen(base) > max) {
        ed_snprintf(num, sizeof num, "%ld", max);
        ed_snprintf(msg, sizeof msg, RES(a, ED_FS_LONG_NAME), base, num);
        tell(a, 0, msg);
        return 0;
    }
    if (!same && ed_file_exists(path)) {
        ed_snprintf(msg, sizeof msg, RES(a, ED_FS_ASK_REPLACE), base);
        return yes_no(a, msg);
    }
    return 1;
}

static void hint2(ed_app *a, int what, const char *s1, const char *s2)
{
    char msg[1300];

    ed_snprintf(msg, sizeof msg, RES(a, what), s1, s2);
    ed_app_hint(a, msg);
}

/* ---- the model's state ---------------------------------------------- */

int ed_file_modified(ed_app *a)
{
    return ed_un_state(&a->model.un) != a->saved;
}

void ed_file_title(ed_app *a)
{
    char t[sizeof a->title];
    const char *base = a->path[0] ? ed_basename(a->path) :
                       RES(a, ED_FS_UNTITLED);
    Arg args[2];

    ed_snprintf(t, sizeof t, "%s%s%s", base, ed_file_modified(a) ?
                RES(a, ED_FS_MODIFIED) : "", RES(a, ED_FS_TITLE));
    if (strcmp(t, a->title) == 0)
        return;
    ed_strlcpy(a->title, t, sizeof a->title);
    XtSetArg(args[0], XmNtitle, a->title);
    XtSetArg(args[1], XmNiconName, base);
    XtSetValues(a->top, args, 2);
}

static void as_remove(void);

static void now_saved(ed_app *a, const char *path)
{
    if (path != a->path)
        ed_strlcpy(a->path, path, sizeof a->path);
    a->saved = ed_un_state(&a->model.un);
    ed_file_title(a);
    as_remove();
}

/* before the model goes: 1 go on (saved, or the user lets it go) */
static int keep_changes(ed_app *a)
{
    char msg[1300];

    if (!ed_file_modified(a))
        return 1;
    ed_snprintf(msg, sizeof msg, RES(a, ED_FS_ASK_SAVE),
                a->path[0] ? ed_basename(a->path) : RES(a, ED_FS_UNTITLED));
    switch (save_dont_cancel(a, msg)) {
    case 1:
        return ed_file_save(a);
    case 2:
        return 1;
    default:
        return 0;
    }
}

/* ---- the commands ----------------------------------------------------- */

void ed_file_new(ed_app *a)
{
    if (!keep_changes(a))
        return;
    ed_vp_new(a->vp);
    ed_printer_model(a);
    a->path[0] = '\0';
    now_saved(a, a->path);
}

/* Read file as the model, whose own file is then path (recovered: an
   autosave, the model unsaved). */
static int open_file(ed_app *a, const char *file, const char *path,
                     int recovered)
{
    char *data, err[600], msg[1300];
    size_t len;
    ed_etdinfo inf;
    int ok;

    if (!ed_file_read(file, &data, &len, err, sizeof err)) {
        ed_snprintf(msg, sizeof msg, RES(a, ED_FS_CANT_OPEN), err);
        tell(a, 0, msg);
        return 0;
    }
    ed_vp_stop(a->vp);
    ok = ed_etd_read(&a->model, data, len, &inf);
    ed_free(data);
    if (!ok) {
        if (inf.line > 0)
            ed_snprintf(err, sizeof err, "%s, line %d: %s",
                        ed_basename(file), inf.line, inf.err);
        else
            ed_snprintf(err, sizeof err, "%s: %s", ed_basename(file),
                        inf.err);
        ed_snprintf(msg, sizeof msg, RES(a, ED_FS_CANT_OPEN), err);
        tell(a, 0, msg);
        return 0;
    }
    ed_vp_opened(a->vp, inf.has_cam ? &inf.cam : NULL);
    ed_printer_model(a);
    now_saved(a, path);
    if (recovered) {
        a->saved = -1;                  /* no state is -1: unsaved */
        ed_file_title(a);
    }
    ed_menus_refresh(a);
    hint2(a, recovered ? ED_FS_RECOVERED : ED_FS_OPENED,
          path[0] ? ed_basename(path) : RES(a, ED_FS_UNTITLED), "");
    if (inf.skipped > 0) {
        char num[32];

        ed_snprintf(num, sizeof num, "%d", inf.skipped);
        ed_snprintf(msg, sizeof msg, RES(a, ED_FS_SKIPPED),
                    ed_basename(file), num);
        tell(a, 1, msg);
    }
    return 1;
}

int ed_file_open_path(ed_app *a, const char *path)
{
    return open_file(a, path, path, 0);
}

void ed_file_open(ed_app *a)
{
    char path[1024], dir[1024];

    if (!keep_changes(a))
        return;
    dir_of(a->path, dir, sizeof dir);
    if (choose(a, ED_FS_T_OPEN, ".etd", NULL, dir, path, sizeof path,
               NULL))
        ed_file_open_path(a, path);
}

/* File > Import > STL: a new group, selected, then Zoom Extents */
static double mm_of(const char *u)
{
    static const char *const nm[] = { "mm", "cm", "m", "in", "ft" };
    static const double mm[] = { 1.0, 10.0, 1000.0, 25.4, 304.8 };
    int i;

    for (i = 0; i < 5; i++)
        if (u != NULL && strcmp(u, nm[i]) == 0)
            return mm[i];
    return 1000.0;
}

/* Import a file: STL, OBJ or 3MF, as a group.  The file's own bytes
   say what it is (a 3MF named .stl is read as 3MF).  An OBJ has the
   units and the up axis that the OBJ export writes (objUnits, objUp).
   File > Import and "etchdown -import FILE". */
int ed_file_import_path(ed_app *a, const char *path)
{
    char err[600], msg[1300], num[32], num2[32];
    char *data;
    size_t len;
    double *tri;
    long nt;
    int rc, nf, mesh;

    if (a->model.un.open)
        ed_vp_stop(a->vp);
    if (!ed_file_read(path, &data, &len, err, sizeof err)) {
        ed_snprintf(msg, sizeof msg, RES(a, ED_FS_CANT_IMPORT), err);
        tell(a, 0, msg);
        return 0;
    }
    nt = ed_mesh_parse(data, len, path, mm_of(a->res.obj_units),
                       a->res.obj_up == NULL || a->res.obj_up[0] != 'z',
                       &tri, err, sizeof err);
    ed_free(data);
    if (nt < 0) {
        ed_snprintf(msg, sizeof msg, RES(a, ED_FS_CANT_IMPORT), err);
        tell(a, 0, msg);
        return 0;
    }
    rc = ed_md_import_tris(&a->model, tri, nt, 1, 0, &nf);
    mesh = 0;
    if (rc == ED_G_FAIL) {
        /* not clean faces: as a mesh, if the user wants it so */
        ed_snprintf(msg, sizeof msg, RES(a, ED_FS_ASK_MESH),
                    ed_basename(path), a->model.err);
        a->model.err[0] = '\0';
        if (!mesh_cancel(a, msg)) {
            ed_free(tri);
            return 0;
        }
        rc = ed_md_import_tris(&a->model, tri, nt, 0, 1, &nf);
        mesh = 1;
    }
    ed_free(tri);
    if (rc != ED_G_OK) {
        ed_snprintf(msg, sizeof msg, RES(a, ED_FS_CANT_IMPORT),
                    rc == ED_G_SHORT ? RES(a, ED_FS_NO_TRIS) :
                    a->model.err);
        a->model.err[0] = '\0';
        tell(a, 0, msg);
        return 0;
    }
    ed_md_notify(&a->model);
    ed_vp_command(a->vp, ED_VC_EXTENTS, 0);
    ed_vp_changed(a->vp);
    ed_snprintf(num, sizeof num, "%ld", nt);
    ed_snprintf(num2, sizeof num2, "%d", nf);
    ed_snprintf(msg, sizeof msg,
                RES(a, mesh ? ED_FS_IMPORTED_MESH : ED_FS_IMPORTED),
                ed_basename(path), num, num2);
    ed_app_hint(a, msg);
    return 1;
}

/* File > Import > STL, OBJ, 3MF: a file box, then the file */
void ed_file_import(ed_app *a, int fmt)
{
    static const char *const exts[3] = { ".stl", ".obj", ".3mf" };
    static const int titles[3] = { ED_FS_T_IMPORT, ED_FS_T_IMPOBJ,
                                   ED_FS_T_IMP3MF };
    static char dir[1024];
    char path[1024];

    if (a->model.un.open)
        ed_vp_stop(a->vp);
    if (dir[0] == '\0')
        dir_of(a->path, dir, sizeof dir);
    if (!choose(a, titles[fmt], exts[fmt], NULL, dir, path, sizeof path,
                NULL))
        return;
    dir_of(path, dir, sizeof dir);
    ed_file_import_path(a, path);
}

static int save_to(ed_app *a, const char *path)
{
    ed_sbuf b;
    char err[600], msg[1300];
    int ok;

    if (a->model.un.open)
        ed_vp_stop(a->vp);      /* a tool in the middle of its work */
    ed_sb_init(&b);
    ed_etd_write(&a->model, ed_vp_camera(a->vp), &b);
    ok = ed_file_write(path, b.s, b.n, err, sizeof err);
    ed_sb_free(&b);
    if (!ok) {
        ed_snprintf(msg, sizeof msg, RES(a, ED_FS_CANT_SAVE), err);
        tell(a, 0, msg);
        return 0;
    }
    now_saved(a, path);
    hint2(a, ED_FS_SAVED, ed_basename(path), "");
    return 1;
}

int ed_file_save_as(ed_app *a)
{
    char path[1024], dir[1024], name[300];

    dir_of(a->path, dir, sizeof dir);
    name_as(a, ".etd", name, sizeof name);
    for (;;) {
        if (!choose(a, ED_FS_T_SAVE, ".etd", name, dir, path, sizeof path,
                    NULL))
            return 0;
        with_ext(path, sizeof path, ".etd");
        if (may_write(a, path, strcmp(path, a->path) == 0))
            return save_to(a, path);
        ed_strlcpy(name, ed_basename(path), sizeof name);
        dir_of(path, dir, sizeof dir);
    }
}

int ed_file_save(ed_app *a)
{
    if (a->path[0] == '\0')
        return ed_file_save_as(a);
    return save_to(a, a->path);
}

/* Tools > Print Check: the check an STL export makes, with no file. */
void ed_file_print_check(ed_app *a)
{
    char msg[2000], sum[300], nt[32], ns[32], nc[32];
    ed_xmesh x;
    ed_pcheck pc;

    if (a->model.un.open)
        ed_vp_stop(a->vp);      /* a tool in the middle of its work */
    ed_xm_build(&x, &a->model);
    if (x.nt == 0) {
        ed_xm_free(&x);
        tell(a, 1, RES(a, ED_FS_PC_NOTHING));
        return;
    }
    ed_pc_check(&x, 1, ED_G_TOL, &pc);
    ed_snprintf(nt, sizeof nt, "%d", x.nt);
    ed_snprintf(ns, sizeof ns, "%d", pc.shapes);
    ed_snprintf(nc, sizeof nc, "%d", pc.closed);
    ed_snprintf(sum, sizeof sum, RES(a, ED_FS_PC_SUM), nt, ns, nc);
    ed_xm_free(&x);
    if (pc.bad > 0)
        print_problems(a, &pc, msg, sizeof msg);
    else
        ed_strlcpy(msg, RES(a, ED_FS_CLOSED), sizeof msg);
    ed_strlcpy(msg + strlen(msg), pc.bad > 0 ? "\n\n" : "\n",
               sizeof msg - strlen(msg));
    ed_strlcpy(msg + strlen(msg), sum, sizeof msg - strlen(msg));
    tell(a, pc.bad > 0 ? 1 : 2, msg);
}

void ed_file_export(ed_app *a, int fmt)
{
    static const char *const exts[4] = { ".stl", ".obj", ".3mf", ".glb" };
    static const int titles[4] = { ED_FS_T_STL, ED_FS_T_OBJ, ED_FS_T_3MF,
                                   ED_FS_T_GLTF };
    static int only_sel;        /* the box, as the user last left it */
    const char *ext = exts[fmt];
    int obj = fmt == 1 || fmt == 3;     /* not for printing */
    size_t l;
    char path[1024], dir[1024], name[300], err[600], msg[1300], num[32];
    ed_xmesh x;
    ed_sbuf b;
    ed_pcheck pc;
    int ok, has_sel;

    if (a->model.un.open)
        ed_vp_stop(a->vp);      /* a tool in the middle of its work */
    ed_md_sel_prune(&a->model);
    has_sel = a->model.nsel > 0;
    ed_xm_build(&x, &a->model);
    if (x.nt == 0) {
        ed_xm_free(&x);
        tell(a, 1, RES(a, ED_FS_NOTHING));
        return;
    }
    dir_of(a->path, dir, sizeof dir);
    name_as(a, ext, name, sizeof name);
    for (;;) {
        ext = exts[fmt];
        if (!choose(a, titles[fmt], ext, name, dir,
                    path, sizeof path, has_sel ? &only_sel : NULL)) {
            ed_xm_free(&x);
            return;
        }
        /* glTF: .glb, or the text .gltf when the name says so */
        l = strlen(path);
        if (fmt == 3 && l > 5 && ed_strcasecmp(path + l - 5, ".gltf") == 0)
            ext = ".gltf";
        with_ext(path, sizeof path, ext);
        if (may_write(a, path, 0))
            break;
        ed_strlcpy(name, ed_basename(path), sizeof name);
        dir_of(path, dir, sizeof dir);
    }
    if (has_sel && only_sel) {
        ed_xm_free(&x);
        ed_xm_build_sel(&x, &a->model);
        if (x.nt == 0) {
            ed_xm_free(&x);
            tell(a, 1, RES(a, ED_FS_NOTHING_SEL));
            return;
        }
    }
    /* the print check, before the file is written; not for OBJ and
       glTF, which are for game engines and Blender */
    memset(&pc, 0, sizeof pc);
    if (!obj) {
        ed_pc_check(&x, fmt == 0, ED_G_TOL, &pc);
        if (pc.bad > 0 && !print_anyway(a, &pc)) {
            ed_xm_free(&x);
            return;
        }
    }
    ed_sb_init(&b);
    if (fmt == 3)
        ed_xm_gltf(&x, strcmp(ext, ".glb") == 0, &b);
    else if (obj)
        ed_xm_obj(&x, mm_of(a->res.obj_units),
                  a->res.obj_up == NULL || a->res.obj_up[0] != 'z',
                  a->res.obj_units != NULL ? a->res.obj_units : "m", &b);
    else if (fmt == 2)
        ed_xm_3mf(&x, &b);
    else
        ed_xm_stl(&x, a->res.stl_format != NULL &&
                  strcmp(a->res.stl_format, "ascii") == 0, &b);
    ok = ed_file_write(path, b.s, b.n, err, sizeof err);
    ed_sb_free(&b);
    if (!ok) {
        ed_snprintf(msg, sizeof msg, RES(a, ED_FS_CANT_SAVE), err);
        tell(a, 0, msg);
    } else {
        ed_snprintf(num, sizeof num, "%d", x.nt);
        ed_snprintf(msg, sizeof msg, RES(a, ED_FS_EXPORTED),
                    ed_basename(path), num);
        if (!obj && pc.bad == 0) {
            ed_strlcpy(msg + strlen(msg), "\n", sizeof msg - strlen(msg));
            ed_strlcpy(msg + strlen(msg), RES(a, ED_FS_CLOSED),
                       sizeof msg - strlen(msg));
        }
        tell(a, 2, msg);
    }
    ed_xm_free(&x);
}

int ed_file_keep(ed_app *a)
{
    return keep_changes(a);
}

void ed_file_untitled(ed_app *a)
{
    a->path[0] = '\0';
    now_saved(a, a->path);
}

/* ---- the autosave ------------------------------------------------------ */

static char as_file[1024];      /* this process's autosave */
static long as_state = -1;      /* the undo state it holds */
static int as_have;             /* it is on disk */
static int as_failed;           /* told once */
static unsigned long as_ms;     /* how often */

static void as_remove(void)
{
    if (as_have)
        remove(as_file);
    as_have = 0;
    as_state = -1;
}

static void as_tick(XtPointer client, XtIntervalId *id)
{
    ed_app *a = (ed_app *)client;
    unsigned long next = as_ms;
    char err[600];
    long st;

    ED_UNUSED(id);
    st = ed_un_state(&a->model.un);
    if (a->model.un.open) {
        next = 5000;            /* a tool is in the middle of a step */
    } else if (st == a->saved) {
        as_remove();
    } else if (st != as_state) {
        if (ed_as_write(&a->model, ed_vp_camera(a->vp), a->path, as_file,
                        err, sizeof err)) {
            as_have = 1;
            as_state = st;
            as_failed = 0;
        } else if (!as_failed) {
            as_failed = 1;
            hint2(a, ED_FS_AS_FAIL, err, "");
        }
    }
    XtAppAddTimeOut(a->ctx, next, as_tick, client);
}

void ed_autosave_start(ed_app *a)
{
    const char *e = getenv("ETCHDOWN_AUTOSAVE");    /* seconds: tests */
    char dir[1024];
    long secs = e != NULL ? atol(e) : 60L * a->res.autosave_min;

    if (secs <= 0)
        return;
    if (!ed_as_dir(dir, sizeof dir)) {
        ed_warn("no autosave: cannot make $HOME/.etchdown");
        return;
    }
    ed_as_file(dir, ed_pid(), as_file, sizeof as_file);
    as_ms = (unsigned long)secs * 1000UL;
    XtAppAddTimeOut(a->ctx, as_ms, as_tick, (XtPointer)a);
}

void ed_autosave_end(ed_app *a)
{
    ED_UNUSED(a);
    as_remove();
}

int ed_file_recover(ed_app *a)
{
    char dir[1024], when[64], msg[1500];
    ed_asfound f;
    time_t t;
    struct tm *tm;

    if (!ed_as_dir(dir, sizeof dir) || !ed_as_find(dir, &f))
        return 0;
    t = (time_t)f.when;
    tm = localtime(&t);
    if (tm == NULL || strftime(when, sizeof when, "%Y-%m-%d %H:%M", tm) == 0)
        ed_strlcpy(when, "?", sizeof when);
    ed_snprintf(msg, sizeof msg, RES(a, ED_FS_RECOVER),
                f.path[0] ? ed_basename(f.path) : RES(a, ED_FS_UNTITLED),
                when);
    if (!recover_discard(a, msg)) {
        remove(f.file);
        return 0;
    }
    if (!open_file(a, f.file, f.path, 1))
        return 0;               /* told; the file stays for a look */
    remove(f.file);
    return 1;
}
