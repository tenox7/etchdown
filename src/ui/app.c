/*
 * app.c - Xt/Motif setup, fallback resources and the event loop.
 *
 * Integer resources are always set through XtSetArg() arrays, never
 * XtVaSetValues(): Xt reads varargs as long (XtArgVal), and an int
 * passed through "..." is not a long on LP64 targets (Alpha, Linux).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xatom.h>
#include <Xm/Xm.h>
#include <X11/StringDefs.h> /* XtRInt...: X11R4 Intrinsic.h lacks them */
#include <Xm/AtomMgr.h>     /* Motif 1.2: XmInternAtom, for Protocols.h */
#include <Xm/Protocols.h>
#include "port/ed_port.h"
#include "render/r_pex.h"
#include "render/r_ogl.h"
#include "ui/ndof.h"
#include "render/r_phigs.h"
#include "ui/app.h"
#include "ui/viewport.h"
#include "ui/speed.h"

/*
 * Compiled-in defaults, so EtchDown runs with nothing installed
 * (HPUX9.md section 3).  An EtchDown app-defaults file may override them.
 */
static String fallback[] = {
    "EtchDown.title: Untitled - EtchDown",
    "EtchDown.iconName: EtchDown",

    /* IRIX 5 and 6: the colors and fonts of the desktop's scheme
       (IndigoMagic or the user's), as SGI's own programs.  CDE and VUE
       give theirs without a resource.  No colors or fonts here: they
       would hide the desktop's. */
    "*sgiMode: True",
    "*useSchemes: all",
#if defined(OC_IRIX4)
    /* IRIX 4 has no schemes, and Motif's own font there is a wide
       typewriter one: the font of SGI's programs on that system */
    "*fontList: -adobe-helvetica-bold-r-normal--14-*",
#endif

    "*menuBar.file.labelString: File",
    "*menuBar.file.mnemonic: F",
    "*fileMenu.new.labelString: New",
    "*fileMenu.new.mnemonic: N",
    "*fileMenu.open.labelString: Open...",
    "*fileMenu.open.mnemonic: O",
    "*fileMenu.save.labelString: Save",
    "*fileMenu.save.mnemonic: S",
    "*fileMenu.saveAs.labelString: Save As...",
    "*fileMenu.saveAs.mnemonic: A",
    "*fileMenu.import.labelString: Import",
    "*fileMenu.import.mnemonic: I",
    "*importMenu.importStl.labelString: STL...",
    "*importMenu.importStl.mnemonic: S",
    "*importMenu.import3mf.labelString: 3MF...",
    "*importMenu.import3mf.mnemonic: 3",
    "*importMenu.importObj.labelString: OBJ...",
    "*importMenu.importObj.mnemonic: O",
    "*fileMenu.export.labelString: Export",
    "*fileMenu.export.mnemonic: E",
    "*exportMenu.exportStl.labelString: STL (3D printing)...",
    "*exportMenu.exportStl.mnemonic: S",
    "*exportMenu.export3mf.labelString: 3MF (3D printing, slicers)...",
    "*exportMenu.export3mf.mnemonic: 3",
    "*exportMenu.exportObj.labelString: OBJ (Blender, games)...",
    "*exportMenu.exportObj.mnemonic: O",
    "*exportMenu.exportGltf.labelString: glTF (Blender, game engines)...",
    "*exportMenu.exportGltf.mnemonic: g",
    "*fileMenu.quit.labelString: Quit",
    "*fileMenu.quit.mnemonic: Q",

    "*menuBar.edit.labelString: Edit",
    "*menuBar.edit.mnemonic: E",
    "*editMenu.undo.labelString: Undo",
    "*editMenu.undo.mnemonic: U",
    "*editMenu.redo.labelString: Redo",
    "*editMenu.redo.mnemonic: R",
    "*editMenu.cut.labelString: Cut",
    "*editMenu.cut.mnemonic: t",
    "*editMenu.copy.labelString: Copy",
    "*editMenu.copy.mnemonic: C",
    "*editMenu.paste.labelString: Paste",
    "*editMenu.paste.mnemonic: P",
    "*editMenu.pasteInPlace.labelString: Paste in Place",
    "*editMenu.pasteInPlace.mnemonic: i",
    "*editMenu.erase.labelString: Erase",
    "*editMenu.erase.mnemonic: E",
    "*editMenu.selectAll.labelString: Select All",
    "*editMenu.selectAll.mnemonic: A",
    "*editMenu.selectNone.labelString: Select None",
    "*editMenu.selectNone.mnemonic: N",
    "*editMenu.makeGroup.labelString: Make Group",
    "*editMenu.makeGroup.mnemonic: G",
    "*editMenu.makeComponent.labelString: Make Component",
    "*editMenu.makeComponent.mnemonic: k",
    "*editMenu.explode.labelString: Explode",
    "*editMenu.explode.mnemonic: x",
    "*editMenu.makeUnique.labelString: Make Unique",
    "*editMenu.makeUnique.mnemonic: q",
    "*editMenu.editGroup.labelString: Edit Group",
    "*editMenu.editGroup.mnemonic: d",
    "*editMenu.closeGroup.labelString: Close Group",
    "*editMenu.closeGroup.mnemonic: o",
    "*editMenu.intersectFaces.labelString: Intersect Faces",
    "*editMenu.intersectFaces.mnemonic: F",
    "*intersectFacesMenu.intersectModel.labelString: With Model",
    "*intersectFacesMenu.intersectModel.mnemonic: M",
    "*intersectFacesMenu.intersectSelection.labelString: With Selection",
    "*intersectFacesMenu.intersectSelection.mnemonic: S",
    "*intersectFacesMenu.intersectContext.labelString: With Context",
    "*intersectFacesMenu.intersectContext.mnemonic: C",
    "*editMenu.reverseFaces.labelString: Reverse Faces",
    "*editMenu.reverseFaces.mnemonic: v",
    "*editMenu.activeCut.labelString: Active Cut",
    "*editMenu.deleteGuides.labelString: Delete Guides",
    "*editMenu.deleteGuides.mnemonic: l",
    "*contextMenu.entityInfo.labelString: Entity Info",
    "*contextMenu.erase.labelString: Erase",
    "*contextMenu.intersectFaces.labelString: Intersect Faces",
    "*contextMenu.reverseFaces.labelString: Reverse Faces",
    "*contextMenu.activeCut.labelString: Active Cut",
    "*contextMenu.makeGroup.labelString: Make Group",
    "*contextMenu.explode.labelString: Explode",
    "*contextMenu.makeComponent.labelString: Make Component",
    "*contextMenu.makeUnique.labelString: Make Unique",
    "*contextMenu.editGroup.labelString: Edit Group",
    "*contextMenu.closeGroup.labelString: Close Group",
    "*contextMenu.selectAll.labelString: Select All",
    "*contextMenu.selectNone.labelString: Select None",
    "*contextMenu.deleteGuides.labelString: Delete Guides",
    "*contextMenu.dropToBed.labelString: Drop to Bed",
    "*contextMenu.centerOnBed.labelString: Center on Bed",

    "*menuBar.view.labelString: View",
    "*menuBar.view.mnemonic: V",
    "*viewMenu.toolbars.labelString: Toolbars",
    "*viewMenu.toolbars.mnemonic: T",
    "*toolbarsMenu.standard.labelString: Standard",
    "*toolbarsMenu.standard.mnemonic: S",
    "*toolbarsMenu.largeToolSet.labelString: Large Tool Set",
    "*toolbarsMenu.largeToolSet.mnemonic: L",
    "*tip*background: #FFFFE1",
    "*tip*foreground: black",
    "*tip.borderWidth: 1",
    "*tipLabel.marginWidth: 4",
    "*viewMenu.faceStyle.labelString: Face Style",
    "*viewMenu.faceStyle.mnemonic: F",
    "*faceStyleMenu.wireframe.labelString: Wireframe",
    "*faceStyleMenu.wireframe.mnemonic: W",
    "*faceStyleMenu.hiddenLine.labelString: Hidden Line",
    "*faceStyleMenu.hiddenLine.mnemonic: H",
    "*faceStyleMenu.shaded.labelString: Shaded",
    "*faceStyleMenu.shaded.mnemonic: S",
    "*faceStyleMenu.monochrome.labelString: Monochrome",
    "*faceStyleMenu.monochrome.mnemonic: M",
    "*faceStyleMenu.xray.labelString: X-ray",
    "*faceStyleMenu.xray.mnemonic: X",
    "*faceStyleMenu.backEdges.labelString: Back Edges",
    "*faceStyleMenu.backEdges.mnemonic: B",
    "*faceStyleMenu.wireMoving.labelString: Wireframe While Moving",
    "*faceStyleMenu.wireMoving.mnemonic: v",
    "*faceStyleMenu.slideMoving.labelString: Slide Picture to Pan, Zoom",
    "*faceStyleMenu.slideMoving.mnemonic: l",
    "*faceStyleMenu.wireEditing.labelString: Wireframe While Editing",
    "*faceStyleMenu.wireEditing.mnemonic: E",
    "*viewMenu.axes.labelString: Axes",
    "*viewMenu.axes.mnemonic: A",
    "*viewMenu.ground.labelString: Sky and Ground",
    "*viewMenu.ground.mnemonic: G",
    "*viewMenu.hidden.labelString: Hidden Geometry",
    "*viewMenu.hidden.mnemonic: H",
    "*viewMenu.sectionPlanes.labelString: Section Planes",
    "*viewMenu.sectionPlanes.mnemonic: n",
    "*viewMenu.sectionCuts.labelString: Section Cuts",
    "*viewMenu.sectionCuts.mnemonic: C",
    "*viewMenu.printerBed.labelString: Printer Bed",
    "*viewMenu.printerBed.mnemonic: B",
    "*viewMenu.printer.labelString: Printer",
    "*viewMenu.printer.mnemonic: P",
    "*viewMenu.scaleFigure.labelString: Banana for Scale",
    "*viewMenu.scaleFigure.mnemonic: S",

    "*menuBar.camera.labelString: Camera",
    "*menuBar.camera.mnemonic: C",
    "*cameraMenu.previous.labelString: Previous",
    "*cameraMenu.previous.mnemonic: P",
    "*cameraMenu.resetView.labelString: Reset View",
    "*cameraMenu.resetView.mnemonic: R",
    "*cameraMenu.views.labelString: Standard Views",
    "*cameraMenu.views.mnemonic: S",
    "*viewsMenu.iso.labelString: Iso",
    "*viewsMenu.iso.mnemonic: I",
    "*viewsMenu.top.labelString: Top",
    "*viewsMenu.top.mnemonic: T",
    "*viewsMenu.front.labelString: Front",
    "*viewsMenu.front.mnemonic: F",
    "*viewsMenu.right.labelString: Right",
    "*viewsMenu.right.mnemonic: R",
    "*viewsMenu.back.labelString: Back",
    "*viewsMenu.back.mnemonic: B",
    "*viewsMenu.left.labelString: Left",
    "*viewsMenu.left.mnemonic: L",
    "*viewsMenu.bottom.labelString: Bottom",
    "*viewsMenu.bottom.mnemonic: o",
    "*cameraMenu.parallel.labelString: Parallel Projection",
    "*cameraMenu.parallel.mnemonic: a",
    "*cameraMenu.perspective.labelString: Perspective",
    "*cameraMenu.perspective.mnemonic: e",
    "*cameraMenu.ndofFly.labelString: 3D Mouse Flies the Camera",
    "*cameraMenu.ndofFly.mnemonic: 3",
    "*cameraMenu.zoomWindow.labelString: Zoom Window",
    "*cameraMenu.zoomWindow.mnemonic: W",
    "*cameraMenu.zoomExtents.labelString: Zoom Extents",
    "*cameraMenu.zoomExtents.mnemonic: x",
    "*cameraMenu.zoomIn.labelString: Zoom In",
    "*cameraMenu.zoomIn.mnemonic: I",
    "*cameraMenu.zoomOut.labelString: Zoom Out",
    "*cameraMenu.zoomOut.mnemonic: O",

    "*menuBar.draw.labelString: Draw",
    "*menuBar.draw.mnemonic: r",
    "*drawMenu.line.labelString: Line",
    "*drawMenu.line.mnemonic: L",
    "*drawMenu.rectangle.labelString: Rectangle",
    "*drawMenu.rectangle.mnemonic: R",
    "*drawMenu.circle.labelString: Circle",
    "*drawMenu.circle.mnemonic: C",
    "*drawMenu.polygon.labelString: Polygon",
    "*drawMenu.polygon.mnemonic: P",
    "*drawMenu.arcCenter.labelString: Arc",
    "*drawMenu.arcCenter.mnemonic: A",
    "*drawMenu.arc.labelString: 2 Point Arc",
    "*drawMenu.arc.mnemonic: 2",
    "*drawMenu.arc3.labelString: 3 Point Arc",
    "*drawMenu.arc3.mnemonic: 3",

    "*menuBar.tools.labelString: Tools",
    "*menuBar.tools.mnemonic: T",
    "*toolsMenu.select.labelString: Select",
    "*toolsMenu.select.mnemonic: S",
    "*toolsMenu.eraser.labelString: Eraser",
    "*toolsMenu.eraser.mnemonic: E",
    "*toolsMenu.paintBucket.labelString: Paint Bucket",
    "*toolsMenu.paintBucket.mnemonic: B",
    "*toolsMenu.pushpull.labelString: Push/Pull",
    "*toolsMenu.pushpull.mnemonic: u",
    "*toolsMenu.move.labelString: Move",
    "*toolsMenu.move.mnemonic: M",
    "*toolsMenu.rotate.labelString: Rotate",
    "*toolsMenu.rotate.mnemonic: R",
    "*toolsMenu.solidTools.labelString: Solid Tools",
    "*toolsMenu.solidTools.mnemonic: l",
    "*solidToolsMenu.outerShell.labelString: Outer Shell",
    "*solidToolsMenu.outerShell.mnemonic: O",
    "*solidToolsMenu.solidIntersect.labelString: Intersect",
    "*solidToolsMenu.solidIntersect.mnemonic: I",
    "*solidToolsMenu.solidUnion.labelString: Union",
    "*solidToolsMenu.solidUnion.mnemonic: U",
    "*solidToolsMenu.solidSubtract.labelString: Subtract",
    "*solidToolsMenu.solidSubtract.mnemonic: S",
    "*solidToolsMenu.solidTrim.labelString: Trim",
    "*solidToolsMenu.solidTrim.mnemonic: T",
    "*solidToolsMenu.solidSplit.labelString: Split",
    "*solidToolsMenu.solidSplit.mnemonic: p",
    "*toolsMenu.followMe.labelString: Follow Me",
    "*toolsMenu.followMe.mnemonic: w",
    "*toolsMenu.offset.labelString: Offset",
    "*toolsMenu.offset.mnemonic: f",
    "*toolsMenu.protractor.labelString: Protractor",
    "*toolsMenu.protractor.mnemonic: c",
    "*toolsMenu.scale.labelString: Scale",
    "*toolsMenu.scale.mnemonic: c",
    "*toolsMenu.tape.labelString: Tape Measure",
    "*toolsMenu.tape.mnemonic: T",
    "*toolsMenu.dimension.labelString: Dimension",
    "*toolsMenu.dimension.mnemonic: n",
    "*toolsMenu.sectionPlane.labelString: Section Plane",
    "*toolsMenu.sectionPlane.mnemonic: i",
    "*toolsMenu.text3d.labelString: 3D Text...",
    "*toolsMenu.text3d.mnemonic: x",
    "*text3d.dialogTitle: 3D Text",
    "*text3d*textLabel.labelString: Text",
    "*text3d*sizeLabel.labelString: Height",
    "*text3d*depthLabel.labelString: Depth",
    "*text3d*text.columns: 28",
    "*text3d*text.value: EtchDown",
    "*text3d*size.value: 10mm",
    "*text3d*depth.value: 2mm",
    "*text3d*place.labelString: Place",
    "*text3d*close.labelString: Close",
    "*toolsMenu.orbit.labelString: Orbit",
    "*toolsMenu.orbit.mnemonic: O",
    "*toolsMenu.pan.labelString: Pan",
    "*toolsMenu.pan.mnemonic: P",
    "*toolsMenu.zoom.labelString: Zoom",
    "*toolsMenu.zoom.mnemonic: Z",
    "*toolsMenu.dropToBed.labelString: Drop to Bed",
    "*toolsMenu.dropToBed.mnemonic: D",
    "*toolsMenu.centerOnBed.labelString: Center on Bed",
    "*toolsMenu.centerOnBed.mnemonic: B",
    "*toolsMenu.printCheck.labelString: Print Check",
    "*toolsMenu.printCheck.mnemonic: h",

    "*menuBar.window.labelString: Window",
    "*menuBar.window.mnemonic: W",
    "*windowMenu.entityInfo.labelString: Entity Info",
    "*windowMenu.entityInfo.mnemonic: E",
    "*entityInfo.dialogTitle: Entity Info",
    "*entityInfo.width: 260",
    "*entityInfo*infoText.marginWidth: 8",
    "*entityInfo*infoText.marginHeight: 8",
    "*windowMenu.tags.labelString: Tags",
    "*windowMenu.tags.mnemonic: T",
    "*tags.dialogTitle: Tags",
    "*tags.width: 320",
    "*tags.height: 320",
    "*tags*showHide.labelString: Show/Hide",
    "*tags*new.labelString: New",
    "*tags*rename.labelString: Rename",
    "*tags*assign.labelString: Tag Selection",
    "*tags*delete.labelString: Delete",
    "*tags*close.labelString: Close",
    "*windowMenu.materials.labelString: Materials",
    "*windowMenu.materials.mnemonic: M",
    "*materials.dialogTitle: Materials",
    "*materials.width: 260",
    "*materials*matList.visibleItemCount: 6",
    "*materials*red.titleString: Red",
    "*materials*green.titleString: Green",
    "*materials*blue.titleString: Blue",
    "*materials*new.labelString: New",
    "*materials*apply.labelString: Apply",
    "*materials*delete.labelString: Delete",
    "*materials*close.labelString: Close",
    "*editMenu.hide.labelString: Hide",
    "*editMenu.hide.mnemonic: H",
    "*editMenu.unhideAll.labelString: Unhide All",
    "*contextMenu.hide.labelString: Hide",
    "*windowMenu.outliner.labelString: Outliner",
    "*windowMenu.outliner.mnemonic: O",
    "*outliner.dialogTitle: Outliner",
    "*outliner.width: 280",
    "*outliner.height: 340",
    "*outliner*close.labelString: Close",
    "*windowMenu.components.labelString: Components",
    "*windowMenu.components.mnemonic: C",
    "*components.dialogTitle: Components",
    "*components*compText.labelString: Components in the model:",
    "*components*compText.marginWidth: 8",
    "*components*compText.marginHeight: 6",
    "*components.width: 320",
    "*components.height: 300",
    "*components*rename.labelString: Rename",
    "*components*selectAll.labelString: Select",
    "*components*place.labelString: Place",
    "*components*close.labelString: Close",
    "*windowMenu.solidCheck.labelString: Solid Check",
    "*windowMenu.solidCheck.mnemonic: S",
    "*files*selectionOnly.labelString: Export only the selection",
    /* the file box: large, and the same size in every folder */
    "*files.width: 600",
    "*files.height: 500",
    "*files.resizePolicy: resize_none",
    /* Motif 2: folder names without their path, so the file list gets
       half of the width (Motif 1.2 has no pathMode) */
    "*files.pathMode: path_mode_relative",
    "*solidCheck.dialogTitle: Solid Check",
    "*solidCheck*inspectList.width: 360",
    "*solidCheck*inspectText.marginWidth: 8",
    "*solidCheck*inspectText.marginHeight: 8",
    "*solidCheck*inspectList.visibleItemCount: 6",
    "*solidCheck*fix.labelString: Fix",
    "*solidCheck*fixAll.labelString: Fix All",
    "*solidCheck*zoom.labelString: Zoom",
    "*solidCheck*close.labelString: Close",
    "*ask.dialogTitle: EtchDown",
    "*saveChanges.dialogTitle: EtchDown",
    "*printCheck.dialogTitle: Print Check",
    "*replace.dialogTitle: EtchDown",
    "*fileError.dialogTitle: EtchDown",
    "*fileWarning.dialogTitle: EtchDown",
    "*fileNote.dialogTitle: EtchDown",
    "*recover.dialogTitle: EtchDown",
    "*importMesh.dialogTitle: EtchDown",

    "*menuBar.debug.labelString: Debug",
    "*menuBar.debug.mnemonic: D",
    "*debugMenu.scenes.labelString: Scenes",
    "*debugMenu.scenes.mnemonic: S",
    "*scenesMenu.cube.labelString: Cube",
    "*scenesMenu.cube.mnemonic: C",
    "*scenesMenu.stairs.labelString: Stairs",
    "*scenesMenu.stairs.mnemonic: t",
    "*scenesMenu.stress.labelString: Stress (5,000 edges)",
    "*scenesMenu.stress.mnemonic: S",
    "*scenesMenu.house.labelString: House",
    "*scenesMenu.house.mnemonic: H",
    "*scenesMenu.village.labelString: Village",
    "*scenesMenu.village.mnemonic: V",
    "*scenesMenu.castle.labelString: Castle (print)",
    "*scenesMenu.castle.mnemonic: a",
    "*scenesMenu.chess.labelString: Chess Set (print)",
    "*scenesMenu.chess.mnemonic: e",
    "*scenesMenu.vase.labelString: Twisted Vase (print)",
    "*scenesMenu.vase.mnemonic: T",
    "*scenesMenu.gears.labelString: Gears (print)",
    "*scenesMenu.gears.mnemonic: G",
#ifdef ED_SGI_LOGO
    "*scenesMenu.sgiLogo.labelString: SGI Logo",
    "*scenesMenu.sgiLogo.mnemonic: L",
#endif
    "*debugMenu.spin.labelString: Spin",
    "*debugMenu.spin.mnemonic: p",
    "*debugMenu.fps.labelString: Show Frame Rate",
    "*debugMenu.fps.mnemonic: F",
    "*debugMenu.lod.labelString: Navigation LOD",
    "*debugMenu.lod.mnemonic: L",
    "*debugMenu.validate.labelString: Validate Model",
    "*debugMenu.validate.mnemonic: V",
    "*debugMenu.dump.labelString: Dump Model to Standard Output",
    "*debugMenu.dump.mnemonic: D",
    "*debugMenu.graphicsInfo.labelString: Graphics Info...",
    "*debugMenu.graphicsInfo.mnemonic: G",
    "*gfxInfo.dialogTitle: Graphics Info",
    "*gfxInfo*text.rows: 30",
    "*gfxInfo*text.columns: 80",
    "*gfxInfo*close.labelString: Close",

    "*menuBar.help.labelString: Help",
    "*menuBar.help.mnemonic: H",
    "*editMenu.preferences.labelString: Preferences...",
    "*editMenu.preferences.mnemonic: s",
    "*prefs.dialogTitle: Preferences",
    "*prefs.mouse.title: 3D Mouse",
    "*prefs*m3dDevice.labelString: 3D Mouse (Spaceball, SpaceMouse, "
        "SpaceNavigator)",
    "*prefs*m3dMotion.labelString: Motion",
    "*prefs*m3dInvert.labelString: Directions",
    "*prefs*deviceLabel.labelString: Device:",
    "*prefs*device.labelString:",
    "*prefs*dev_auto.labelString: The first that answers",
    "*prefs*dev_off.labelString: None",
    "*prefs*dev_spacenavd.labelString: spacenavd",
    "*prefs*dev_magellan.labelString: Magellan X protocol",
    "*prefs*dev_xinput.labelString: X Input device",
    "*prefs*dev_evdev.labelString: Linux event device",
    "*prefs*pathLabel.labelString: Socket, name or file:",
    "*prefs*path.columns: 24",
    "*prefs*foundLabel.labelString: Now:",
    "*prefs*modeLabel.labelString: The cap moves:",
    "*prefs*modeObject.labelString: The model",
    "*prefs*modeFly.labelString: The camera",
    "*prefs*tsensLabel.labelString: Pan and zoom speed:",
    "*prefs*rsensLabel.labelString: Rotation speed:",
    "*prefs*deadLabel.labelString: Deadzone:",
    "*prefs*zoomLabel.labelString: The cap zooms:",
    "*prefs*zoomForward.labelString: Forward and back",
    "*prefs*zoomUp.labelString: Up and down",
    "*prefs*invPanLabel.labelString: Invert pan:",
    "*prefs*invRotLabel.labelString: Invert rotation:",
    "*prefs*x.labelString: X",
    "*prefs*y.labelString: Y",
    "*prefs*z.labelString: Z",
    "*prefs*centerLabel.labelString: Orbit about:",
    "*prefs*centerAuto.labelString: What is in view",
    "*prefs*centerTarget.labelString: The view's center",
    "*prefs*ok.labelString: OK",
    "*prefs*apply.labelString: Apply",
    "*prefs*cancel.labelString: Cancel",
    /* Preferences > Keys and Buttons (keyspage.c) */
    "*prefs.keys.title: Keys and Buttons",
    "*prefs*keysPreset.labelString: Preset",
    "*prefs*presetLabel.labelString: Start from:",
    "*prefs*preset.labelString:",
    "*prefs*etchdown.labelString: EtchDown (SketchUp's keys)",
    "*prefs*blender.labelString: Blender",
    "*prefs*maya.labelString: Maya",
    "*prefs*keysActions.labelString: Actions",
    "*prefs*findLabel.labelString: Find:",
    "*prefs*find.columns: 30",
    "*prefs*keyList.visibleItemCount: 14",
    "*prefs*keysEdit.labelString: The Selected Action's Keys and Buttons",
    "*prefs*actionLabel.labelString: Action:",
    "*prefs*primaryLabel.labelString: Shortcut:",
    "*prefs*alternateLabel.labelString: Alternate:",
    "*prefs*mod.labelString:",
    "*prefs*key.labelString:",
    "*prefs*mod_none.labelString: -",
    "*prefs*mod_ctrl.labelString: Ctrl",
    "*prefs*mod_alt.labelString: Alt",
    "*prefs*mod_shift.labelString: Shift",
    "*prefs*mod_super.labelString: Super",
    "*prefs*key_none.labelString: None",
    "*prefs*kg_letter.labelString: Letters",
    "*prefs*kg_digit.labelString: Digits",
    "*prefs*kg_fkey.labelString: Function Keys",
    "*prefs*kg_edit.labelString: Editing and Arrows",
    "*prefs*kg_punct.labelString: Punctuation",
    "*prefs*kg_keypad.labelString: Keypad",
    "*prefs*kg_mouse.labelString: Mouse Buttons",
    "*prefs*kg_ndof.labelString: 3D Mouse Buttons",
    "*prefs*kg_other.labelString: Other",
    "*prefs*capture.labelString: Capture",
    "*prefs*clear.labelString: Clear",
    "*keysAsk.dialogTitle: Keys and Buttons",
    /* the Keys page's names of actions in no menu (keys.c) */
    "EtchDown.actionLabel.escape: Esc (cancel the tool)",
    "EtchDown.actionLabel.toggleProjection: Camera > Parallel/Perspective",
    "EtchDown.actionLabel.ndofRotate: 3D Mouse > Rotation Off/On",
    "EtchDown.actionLabel.ndofPanZoom: 3D Mouse > Pan and Zoom Off/On",
    "EtchDown.actionLabel.ndofDominant: 3D Mouse > Strongest Axis Only",
    "EtchDown.actionLabel.ndofFaster: 3D Mouse > Faster",
    "EtchDown.actionLabel.ndofSlower: 3D Mouse > Slower",
    "EtchDown.actionLabel.orbitDrag: Mouse > Orbit (drag)",
    "EtchDown.actionLabel.panDrag: Mouse > Pan (drag)",
    "EtchDown.actionLabel.zoomDrag: Mouse > Zoom (drag)",
    "EtchDown.actionLabel.wheelZoomIn: Mouse > Zoom In at the Pointer",
    "EtchDown.actionLabel.wheelZoomOut: Mouse > Zoom Out at the Pointer",
    "EtchDown.actionLabel.contextMenu: Mouse > Context Menu",
    /* the Keys page's notes and questions (keyspage.c) */
    "EtchDown.keysText.keyNone: None",
    "EtchDown.keysText.refTyping: Not set: %s types into the Measurements "
        "box.  Add Ctrl or Alt.",
    "EtchDown.keysText.refFixed: Not set: %s is EtchDown's own (Enter, "
        "Backspace, Esc, arrows).",
    "EtchDown.keysText.refTool: Not set: the left button is the tools'.  "
        "Add Alt or Super.",
    "EtchDown.keysText.refMouse: Not set: %s is no mouse button (the wheel "
        "does not drag).",
    "EtchDown.keysText.refMods: Not set: two modifiers at most.",
    "EtchDown.keysText.askMove: %s is the shortcut of\\n%s.\\n\\n"
        "Move it to %s?",
    "EtchDown.keysText.move: Move",
    "EtchDown.keysText.notMoved: Not set: %s stays with %s.",
    "EtchDown.keysText.moved: %s moved here from %s.",
    "EtchDown.keysText.capture: Press the keys, click a mouse button or "
        "press a 3D mouse button.  Esc cancels.",
    "EtchDown.keysText.noGrab: Another program holds the keyboard.",
    "EtchDown.keysText.askPreset: Set every key and button as the %s "
        "preset has them?\\nWhat you changed is lost.",
    "EtchDown.keysText.replace: Set Them",
    /* what keys and buttons are called (bind.c has their names; a key
       with no line here shows its name) */
    "EtchDown.keyName.space: Space",
    "EtchDown.keyName.Return: Enter",
    "EtchDown.keyName.BackSpace: Backspace",
    "EtchDown.keyName.Escape: Esc",
    "EtchDown.keyName.Prior: Page Up",
    "EtchDown.keyName.Next: Page Down",
    "EtchDown.keyName.KP: Keypad",
    "EtchDown.keyName.KP_Decimal: Keypad .",
    "EtchDown.keyName.KP_Divide: Keypad /",
    "EtchDown.keyName.KP_Multiply: Keypad *",
    "EtchDown.keyName.KP_Subtract: Keypad -",
    "EtchDown.keyName.KP_Add: Keypad +",
    "EtchDown.keyName.KP_Enter: Keypad Enter",
    "EtchDown.keyName.Button1: Left Button",
    "EtchDown.keyName.Button2: Middle Button",
    "EtchDown.keyName.Button3: Right Button",
    "EtchDown.keyName.Button4: Wheel Up",
    "EtchDown.keyName.Button5: Wheel Down",
    "EtchDown.keyName.Button6: Wheel Left",
    "EtchDown.keyName.Button7: Wheel Right",
    "EtchDown.keyName.Button8: Back Button",
    "EtchDown.keyName.Button9: Forward Button",
    "EtchDown.keyName.Ndof: 3D Mouse",
    "EtchDown.keyName.Ndof_menu: Menu",
    "EtchDown.keyName.Ndof_fit: Fit",
    "EtchDown.keyName.Ndof_top: Top",
    "EtchDown.keyName.Ndof_left: Left",
    "EtchDown.keyName.Ndof_right: Right",
    "EtchDown.keyName.Ndof_front: Front",
    "EtchDown.keyName.Ndof_bottom: Bottom",
    "EtchDown.keyName.Ndof_back: Back",
    "EtchDown.keyName.Ndof_rollcw: Roll CW",
    "EtchDown.keyName.Ndof_rollccw: Roll CCW",
    "EtchDown.keyName.Ndof_iso1: ISO 1",
    "EtchDown.keyName.Ndof_iso2: ISO 2",
    "EtchDown.keyName.Ndof_esc: Esc",
    "EtchDown.keyName.Ndof_alt: Alt",
    "EtchDown.keyName.Ndof_shift: Shift",
    "EtchDown.keyName.Ndof_ctrl: Ctrl",
    "EtchDown.keyName.Ndof_rotate: Rotate",
    "EtchDown.keyName.Ndof_panzoom: Pan/Zoom",
    "EtchDown.keyName.Ndof_dominant: Dom",
    "EtchDown.keyName.Ndof_plus: +",
    "EtchDown.keyName.Ndof_minus: -",
    "*helpMenu.about.labelString: About EtchDown",
    "*helpMenu.about.mnemonic: A",
    "*about.dialogTitle: About EtchDown",

    "*viewport.width: 800",
    "*viewport.height: 560",
    "*viewport.marginWidth: 0",
    "*viewport.marginHeight: 0",

    "*vcbLabel.labelString: Measurements",
    "*vcbLabel.alignment: alignment_end",
    "*vcb.columns: 24",
    NULL
};

/* Strings the viewport shows in the status bar, and settings. */
#define ED_RS(name, field, def) \
    { name, "Text", XtRString, sizeof(String), \
      XtOffsetOf(ed_res, field), XtRString, def }

static XtResource resources[] = {
    { "precision", "Precision", XtRInt, sizeof(int),
      XtOffsetOf(ed_res, prec), XtRString, "1" },
    ED_RS("units", units, "mm"),
    ED_RS("faceStyle", face_style, "shaded"),
    ED_RS("usePex", use_pex, "auto"),
    ED_RS("useOpenGL", use_ogl, "auto"),
    ED_RS("usePhigs", use_phigs, "auto"),
    ED_RS("tipFont", tip_font,
          "-*-helvetica-medium-r-normal--12-*-*-*-*-*-*-*"),
    ED_RS("pathModel", path_model, "Model"),
    ED_RS("pathGroup", path_group, "Group"),
    ED_RS("pathSeparator", path_sep, " > "),
    ED_RS("hintZoomWindow", hint_zwin,
       "Drag a rectangle to zoom into.  Esc cancels."),
    ED_RS("hintSelect", hints[ED_HINT_SELECT],
       "Select.  Ctrl adds, Shift toggles, both remove.  Drag left: "
       "crossing."),
    ED_RS("hintLineStart", hints[ED_HINT_LINE0], "Select start point."),
    ED_RS("hintLineEnd", hints[ED_HINT_LINE1],
       "Select the end or type a length.  Arrows lock an axis, Shift a "
       "direction."),
    ED_RS("hintEraser", hints[ED_HINT_ERASER],
       "Click or drag over edges to erase.  Shift hides, Ctrl softens."),
    ED_RS("hintOrbit", hints[ED_HINT_ORBIT],
          "Drag to orbit.  Shift+drag pans."),
    ED_RS("hintPan", hints[ED_HINT_PAN], "Drag to pan."),
    ED_RS("hintZoom", hints[ED_HINT_ZOOM],
          "Drag up to zoom in, down to zoom out."),
    ED_RS("hintRefused", hints[ED_HINT_REFUSED],
       "Not done: too close to other geometry."),
    ED_RS("hintBadValue", hints[ED_HINT_BADVALUE],
          "That value can't be used here."),
    ED_RS("hintRectStart", hints[ED_HINT_RECT0],
       "Select the first corner.  Arrows choose the plane."),
    ED_RS("hintRectEnd", hints[ED_HINT_RECT1],
       "Select the opposite corner, or type the size: 40,20."),
    ED_RS("hintCircleCenter", hints[ED_HINT_CIRCLE0],
       "Select the center.  Arrows choose the axis.  Type 24s: segments."),
    ED_RS("hintCircleRadius", hints[ED_HINT_CIRCLE1],
       "Select the radius, or type it."),
    ED_RS("hintPolygonCenter", hints[ED_HINT_POLY0],
       "Select the center.  Arrows choose the axis.  Type 6s: sides."),
    ED_RS("hintPolygonRadius", hints[ED_HINT_POLY1],
       "Select the radius, or type it."),
    ED_RS("hintArcStart", hints[ED_HINT_ARC0],
       "Select the start point.  Arrows choose the plane."),
    ED_RS("hintArcEnd", hints[ED_HINT_ARC1],
       "Select the end point, or type the length."),
    ED_RS("hintArcBulge", hints[ED_HINT_ARC2],
       "Select the bulge, or type it: 5, 12r (radius), 16s (segments)."),
    ED_RS("hintArcCenter", hints[ED_HINT_ARCC0],
       "Select the center.  Arrows choose the plane."),
    ED_RS("hintArcRadius", hints[ED_HINT_ARCC1],
       "Select where the arc starts, or type the radius."),
    ED_RS("hintArcAngle", hints[ED_HINT_ARCC2],
       "Select where the arc ends, or type the angle.  16s: segments."),
    ED_RS("hintArc3Start", hints[ED_HINT_ARCT0],
       "Select the start point.  Arrows choose the plane."),
    ED_RS("hintArc3Second", hints[ED_HINT_ARCT1],
       "Select a point the arc goes through."),
    ED_RS("hintArc3End", hints[ED_HINT_ARCT2],
       "Select the end point.  16s: segments."),
    ED_RS("hintPushStart", hints[ED_HINT_PUSH0],
       "Select a face to push or pull.  Double-click repeats the last "
       "distance."),
    ED_RS("hintPushMove", hints[ED_HINT_PUSH1],
       "Move to set the distance, or type it.  Hold Ctrl for a new face."),
    ED_RS("hintPushLimit", hints[ED_HINT_PUSHLIM],
       "Offset limited: the face stops where it meets other geometry."),
    ED_RS("hintFollowStart", hints[ED_HINT_FOLLOW0],
       "First select the path (edges or a face's outline), then pick "
       "Follow Me."),
    ED_RS("hintFollowFace", hints[ED_HINT_FOLLOW1],
       "Click the face to sweep along the path."),
    ED_RS("hintSolidFirst", hints[ED_HINT_SOLID0],
       "Click the first solid group."),
    ED_RS("hintSolidSecond", hints[ED_HINT_SOLID1],
       "Click the second solid group."),
    ED_RS("hintCutFirst", hints[ED_HINT_CUT0],
       "Click the solid group to subtract."),
    ED_RS("hintCutSecond", hints[ED_HINT_CUT1],
       "Click the solid group to subtract it from."),
    ED_RS("hintNotSolid", hints[ED_HINT_NOTSOLID],
       "That is not a solid group.  Window > Solid Check shows why."),
    ED_RS("hintSolidEmpty", hints[ED_HINT_SOLIDEMPTY],
       "Not done: nothing would be left."),
    ED_RS("hintSolidFail", hints[ED_HINT_SOLIDFAIL],
       "Not done: the result would not be a solid."),
    ED_RS("hintNoCut", hints[ED_HINT_NOCUT],
       "Not done: no faces cross there."),
    ED_RS("hintPaint", hints[ED_HINT_PAINT],
       "Click to paint.  Ctrl: joined faces, Shift: same material, Alt: "
       "sample."),
    ED_RS("hintMoveStart", hints[ED_HINT_MOVE0],
       "Select the point to move from.  Hold Ctrl to copy."),
    ED_RS("hintMoveEnd", hints[ED_HINT_MOVE1],
       "Select the end or type a distance.  Arrows lock an axis, Shift a "
       "direction."),
    ED_RS("hintRotateCenter", hints[ED_HINT_ROT0],
       "Select the center.  Arrows choose the axis.  Hold Ctrl to copy."),
    ED_RS("hintRotateStart", hints[ED_HINT_ROT1],
       "Select a point that gives the start direction."),
    ED_RS("hintRotateAngle", hints[ED_HINT_ROT2],
       "Turn and click, or type the angle."),
    ED_RS("hintTapeStart", hints[ED_HINT_TAPE0],
       "Select a point or an edge (guide).  Ctrl: no guides.  Type a "
       "length: resize."),
    ED_RS("hintTapeEnd", hints[ED_HINT_TAPE1],
       "Select the point to measure to.  Arrows lock an axis."),
    ED_RS("hintDimStart", hints[ED_HINT_DIM0],
       "Select the first point, or an edge; an arc: its radius."),
    ED_RS("hintDimEnd", hints[ED_HINT_DIM1],
       "Select the second point.  Arrows lock an axis."),
    ED_RS("hintDimLine", hints[ED_HINT_DIM2],
       "Move away and click where the dimension goes, or type how far."),
    ED_RS("hintDimRadius", hints[ED_HINT_DIM3],
       "Move to where the radius goes and click."),
    ED_RS("hintSectPlace", hints[ED_HINT_SECT0],
       "Select a face: the plane lies on it.  Arrows hold an axis."),
    ED_RS("hintSectDepth", hints[ED_HINT_SECT1],
       "Move into the model and click, or type how deep."),
    ED_RS("hintScaleGrip", hints[ED_HINT_SCALE0],
       "Select a grip.  Hold Ctrl to scale about the center."),
    ED_RS("hintScaleDrag", hints[ED_HINT_SCALE1],
       "Move to scale, or type a factor (2), factors (2,1,1) or a size "
       "(45mm)."),
    ED_RS("hintProtCenter", hints[ED_HINT_PROT0],
       "Select the center.  Arrows choose the axis."),
    ED_RS("hintProtBase", hints[ED_HINT_PROT1],
       "Select a point on the base line."),
    ED_RS("hintProtAngle", hints[ED_HINT_PROT2],
       "Turn and click for a guide, or type the angle.  Ctrl: only "
       "measure."),
    ED_RS("hintOffsetFace", hints[ED_HINT_OFFSET0],
       "Select a face to offset its edges."),
    ED_RS("hintOffsetMove", hints[ED_HINT_OFFSET1],
       "Move to set the distance, or type it."),
    ED_RS("hintPaste", hints[ED_HINT_PASTE],
       "Click to place the pasted entities.  Esc cancels."),
    ED_RS("askResize", ask[ED_ASK_RESIZE],
       "Resize the model?\nThe measured distance gets the length you typed."),
    ED_RS("infoNone", iw[ED_IW_NONE], "No selection"),
    ED_RS("infoEdge", iw[ED_IW_EDGE], "Edge"),
    ED_RS("infoFace", iw[ED_IW_FACE], "Face"),
    ED_RS("infoLength", iw[ED_IW_LENGTH], "Length"),
    ED_RS("infoArea", iw[ED_IW_AREA], "Area"),
    ED_RS("infoSize", iw[ED_IW_SIZE], "Size"),
    ED_RS("infoCircle", iw[ED_IW_CIRCLE], "Circle"),
    ED_RS("infoArc", iw[ED_IW_ARC], "Arc"),
    ED_RS("infoPolygon", iw[ED_IW_POLYGON], "Polygon"),
    ED_RS("infoRadius", iw[ED_IW_RADIUS], "radius"),
    ED_RS("infoSegments", iw[ED_IW_SEGMENTS], "segments"),
    ED_RS("infoSoft", iw[ED_IW_SOFT], "Soft"),
    ED_RS("infoSmooth", iw[ED_IW_SMOOTH], "Smooth"),
    ED_RS("infoHidden", iw[ED_IW_HIDDEN], "Hidden"),
    ED_RS("infoEntities", iw[ED_IW_ENTITIES], "entities"),
    ED_RS("infoEdges", iw[ED_IW_EDGES], "edges"),
    ED_RS("infoFaces", iw[ED_IW_FACES], "faces"),
    ED_RS("infoCenter", iw[ED_IW_CENTER], "Center"),
    ED_RS("infoGroup", iw[ED_IW_GROUP], "Group"),
    ED_RS("infoGroups", iw[ED_IW_GROUPS], "groups"),
    ED_RS("infoGuide", iw[ED_IW_GUIDE], "Guide"),
    ED_RS("infoGuidePoint", iw[ED_IW_GPOINT], "Guide Point"),
    ED_RS("infoGuides", iw[ED_IW_GUIDES], "guides"),
    ED_RS("infoPosition", iw[ED_IW_POS], "Position"),
    ED_RS("infoSolid", iw[ED_IW_SOLID], "Solid Group"),
    ED_RS("inspectStray", sw[ED_SI_STRAY], "Stray edges: %d"),
    ED_RS("inspectHole", sw[ED_SI_HOLE], "Hole: %d edges"),
    ED_RS("inspectInner", sw[ED_SI_INNER], "Inner faces: %d"),
    ED_RS("inspectFlap", sw[ED_SI_FLAP], "Flaps: %d faces"),
    ED_RS("inspectReversed", sw[ED_SI_REVERSED], "Reversed faces: %d"),
    ED_RS("inspectShared", sw[ED_SI_SHARED], "Edges on 3 or more faces: %d"),
    ED_RS("inspectTwisted", sw[ED_SI_TWIST], "Twisted edges: %d"),
    ED_RS("inspectCross", sw[ED_SI_CROSS], "Faces that cross: %d"),
    ED_RS("inspectCantCross", sw[ED_SW_CANT_CROSS],
       "Faces that cross can't be fixed here: move one part out, or "
       "erase it."),
    ED_RS("inspectGroups", sw[ED_SI_GROUP], "Groups inside: %d"),
    ED_RS("inspectSolid", sw[ED_SW_SOLID], "Solid.  Volume: %s"),
    ED_RS("inspectNot", sw[ED_SW_NOT], "Not a solid: %d problems."),
    ED_RS("inspectNot1", sw[ED_SW_NOT1], "Not a solid: 1 problem."),
    ED_RS("inspectEmpty", sw[ED_SW_EMPTY],
       "No faces here.  Select a group, or open one."),
    ED_RS("inspectFixed", sw[ED_SW_FIXED], "Problems fixed: %s."),
    ED_RS("inspectRefused", sw[ED_SW_REFUSED], "Can't fix: %s"),
    ED_RS("inspectCantHole", sw[ED_SW_CANT_HOLE],
       "This hole is not flat.  Draw edges across it, then fix again."),
    ED_RS("inspectCantShared", sw[ED_SW_CANT_SHARED],
       "Can't fix: move the parts apart, or erase what joins them."),
    ED_RS("inspectCantGroup", sw[ED_SW_CANT_GROUP],
       "Can't fix: explode the groups inside, or move them out."),
    ED_RS("inspectCantTwist", sw[ED_SW_CANT_TWIST],
       "Can't fix: the faces here can't all look out.  Erase them and "
       "draw them again."),
    ED_RS("inspectNoFix", sw[ED_SW_NOFIX],
       "Nothing here can be fixed by itself."),
    ED_RS("tagUntagged", sw[ED_SW_UNTAGGED], "Untagged"),
    ED_RS("infoVolume", iw[ED_IW_VOLUME], "Volume"),
    ED_RS("infoMass", iw[ED_IW_MASS], "Mass"),
    ED_RS("infoComponent", iw[ED_IW_COMP], "Component"),
    ED_RS("infoSolidComponent", iw[ED_IW_SOLIDC], "Solid Component"),
    ED_RS("infoDefinition", iw[ED_IW_DEF], "Definition"),
    ED_RS("infoInModel", iw[ED_IW_INMODEL], "In model"),
    ED_RS("infoTag", iw[ED_IW_TAG], "Tag"),
    ED_RS("infoMaterial", iw[ED_IW_MATERIAL], "Material"),
    ED_RS("infoFront", iw[ED_IW_FRONT], "Front"),
    ED_RS("infoBack", iw[ED_IW_BACK], "Back"),
    ED_RS("infoDefault", iw[ED_IW_DEFMAT], "Default"),
    ED_RS("infoDimension", iw[ED_IW_DIM], "Dimension"),
    ED_RS("infoDimensions", iw[ED_IW_DIMS], "dimensions"),
    ED_RS("infoSection", iw[ED_IW_SECT], "Section Plane"),
    ED_RS("infoSections", iw[ED_IW_SECTS], "section planes"),
    ED_RS("infoActiveCut", iw[ED_IW_ACTIVE], "Active cut"),
    ED_RS("infoDiameter", iw[ED_IW_DIAMETER], "Diameter"),
    ED_RS("infoDimRadius", iw[ED_IW_DRADIUS], "Radius"),
    ED_RS("tipSquare", stips[ED_ST_SQUARE], "Square"),
    ED_RS("tipGolden", stips[ED_ST_GOLDEN], "Golden Section"),
    ED_RS("tipHalfCircle", stips[ED_ST_HALF], "Half Circle"),
    ED_RS("tipTangent", stips[ED_ST_TANGENT], "Tangent to Edge"),
    ED_RS("tipFree", tips[ED_INF_FREE], ""),
    ED_RS("tipEndpoint", tips[ED_INF_ENDPOINT], "Endpoint"),
    ED_RS("tipMidpoint", tips[ED_INF_MIDPOINT], "Midpoint"),
    ED_RS("tipOnEdge", tips[ED_INF_ONEDGE], "On Edge"),
    ED_RS("tipOnFace", tips[ED_INF_ONFACE], "On Face"),
    ED_RS("tipRed", tips[ED_INF_RED], "On Red Axis"),
    ED_RS("tipGreen", tips[ED_INF_GREEN], "On Green Axis"),
    ED_RS("tipBlue", tips[ED_INF_BLUE], "On Blue Axis"),
    ED_RS("tipOrigin", tips[ED_INF_ORIGIN], "Origin"),
    ED_RS("tipLine", tips[ED_INF_LINE], "On Line"),
    ED_RS("tipCenter", tips[ED_INF_CENTER], "Center"),
    ED_RS("tipFromPoint", tips[ED_INF_FROMPT], "From Point"),
    ED_RS("tipParallel", tips[ED_INF_PARALLEL], "Parallel to Edge"),
    ED_RS("tipPerpendicular", tips[ED_INF_PERP], "Perpendicular to Edge"),
    ED_RS("tipGuidePoint", tips[ED_INF_GPOINT], "Guide Point"),
    ED_RS("tipOnGuide", tips[ED_INF_ONGUIDE], "On Line"),
    ED_RS("tipIntersection", tips[ED_INF_ISECT], "Intersection"),
    ED_RS("tipSectionPoint", tips[ED_INF_SECTPT], "Section Point"),
    ED_RS("tipOnSectionCut", tips[ED_INF_ONSECT], "On Section Cut"),
    ED_RS("tipOnSection", tips[ED_INF_ONCAP], "On Section"),
    ED_RS("labelNone", vl[ED_VL_NONE], "Measurements"),
    ED_RS("labelLength", vl[ED_VL_LENGTH], "Length"),
    ED_RS("labelDimensions", vl[ED_VL_DIMS], "Dimensions"),
    ED_RS("labelRadius", vl[ED_VL_RADIUS], "Radius"),
    ED_RS("labelSides", vl[ED_VL_SIDES], "Sides"),
    ED_RS("labelBulge", vl[ED_VL_BULGE], "Bulge"),
    ED_RS("labelDistance", vl[ED_VL_DIST], "Distance"),
    ED_RS("labelAngle", vl[ED_VL_ANGLE], "Angle"),
    ED_RS("labelScale", vl[ED_VL_SCALE], "Scale"),
    ED_RS("wordUndo", undo_none, "Undo"),
    ED_RS("wordRedo", redo_none, "Redo"),
    ED_RS("wordModelOk", model_ok, "Model OK"),
    ED_RS("wordModelBad", model_bad, "Model broken"),
    ED_RS("fileUntitled", fs[ED_FS_UNTITLED], "Untitled"),
    ED_RS("fileTitle", fs[ED_FS_TITLE], " - EtchDown"),
    ED_RS("fileModified", fs[ED_FS_MODIFIED], " *"),
    ED_RS("fileAskSave", fs[ED_FS_ASK_SAVE], "Save the changes to %s?"),
    ED_RS("fileSave", fs[ED_FS_SAVE], "Save"),
    ED_RS("fileDontSave", fs[ED_FS_DONT_SAVE], "Don't Save"),
    ED_RS("fileAskReplace", fs[ED_FS_ASK_REPLACE],
       "%s is there already.\nReplace it?"),
    ED_RS("fileLongName", fs[ED_FS_LONG_NAME],
       "The name %s is too long.\nThis file system takes names of %s "
       "characters at most."),
    ED_RS("fileCantOpen", fs[ED_FS_CANT_OPEN], "Cannot open the model.\n%s"),
    ED_RS("fileCantSave", fs[ED_FS_CANT_SAVE], "Cannot save.\n%s"),
    ED_RS("fileSkipped", fs[ED_FS_SKIPPED],
       "%s has %s lines this EtchDown does not know:\na newer EtchDown made "
       "it.  If you save it, those lines are lost."),
    ED_RS("fileNothing", fs[ED_FS_NOTHING],
       "Nothing to export: the model has no faces."),
    ED_RS("fileSaved", fs[ED_FS_SAVED], "Saved %s."),
    ED_RS("fileOpened", fs[ED_FS_OPENED], "Opened %s."),
    ED_RS("fileExported", fs[ED_FS_EXPORTED], "Exported %s: %s triangles."),
    ED_RS("fileClosed", fs[ED_FS_CLOSED],
       "The print check found no problems."),
    ED_RS("printProblems", fs[ED_FS_PC_ASK],
       "The print check found problems:\n\n%s\n"
       "A slicer may print this wrong, or not at all."),
    ED_RS("printAnyway", fs[ED_FS_PC_ANYWAY], "Export Anyway"),
    ED_RS("printNothing", fs[ED_FS_PC_NOTHING],
       "Nothing to check: the model has no faces."),
    ED_RS("printSummary", fs[ED_FS_PC_SUM],
       "Checked as an STL export.  Triangles: %s.  Shapes: %s, closed: %s."),
    ED_RS("printOpen", fs[ED_FS_PC_KIND + ED_PC_OPEN],
       "Open edges (not watertight): %s"),
    ED_RS("printNonManifold", fs[ED_FS_PC_KIND + ED_PC_NONMAN],
       "Non-manifold edges (on 3 or more faces): %s"),
    ED_RS("printFlipped", fs[ED_FS_PC_KIND + ED_PC_FLIP],
       "Flipped faces: %s"),
    ED_RS("printInsideOut", fs[ED_FS_PC_KIND + ED_PC_INOUT],
       "Shapes inside out: %s"),
    ED_RS("printNested", fs[ED_FS_PC_KIND + ED_PC_NESTED],
       "Internal shells (a shape inside a shape): %s"),
    ED_RS("printInterior", fs[ED_FS_PC_KIND + ED_PC_INTERIOR],
       "Interior faces: %s"),
    ED_RS("printCrossing", fs[ED_FS_PC_KIND + ED_PC_CROSS],
       "Intersecting shells (shapes that overlap): %s"),
    ED_RS("printDupVertices", fs[ED_FS_PC_KIND + ED_PC_DUPV],
       "Duplicate vertices: %s"),
    ED_RS("printDupFaces", fs[ED_FS_PC_KIND + ED_PC_DUPF],
       "Duplicate faces: %s"),
    ED_RS("titleOpen", fs[ED_FS_T_OPEN], "Open"),
    ED_RS("titleSaveAs", fs[ED_FS_T_SAVE], "Save As"),
    ED_RS("titleExportStl", fs[ED_FS_T_STL], "Export STL"),
    ED_RS("titleExportObj", fs[ED_FS_T_OBJ], "Export OBJ"),
    ED_RS("titleExport3mf", fs[ED_FS_T_3MF], "Export 3MF"),
    ED_RS("titleExportGltf", fs[ED_FS_T_GLTF], "Export glTF"),
    ED_RS("titleImportStl", fs[ED_FS_T_IMPORT], "Import STL"),
    ED_RS("titleImportObj", fs[ED_FS_T_IMPOBJ], "Import OBJ"),
    ED_RS("titleImport3mf", fs[ED_FS_T_IMP3MF], "Import 3MF"),
    ED_RS("fileCantImport", fs[ED_FS_CANT_IMPORT], "Cannot import.\n%s"),
    ED_RS("fileNoTriangles", fs[ED_FS_NO_TRIS],
       "The file has no triangles that can be used."),
    ED_RS("fileImported", fs[ED_FS_IMPORTED],
       "Imported %s: %s triangles, %s faces, as a group."),
    ED_RS("fileAskMesh", fs[ED_FS_ASK_MESH],
       "%s cannot be imported as clean faces.\n"
       "Some of its triangles cut through each other, face the\n"
       "wrong way, or do not meet edge to edge.\n"
       "(The first fault: %s.)\n\n"
       "Import as Mesh: you get the triangles as the file has them,\n"
       "in a group.  You can look at it, move, turn and scale it,\n"
       "and export and print it.  Edits inside the group are not\n"
       "checked and can break it.  Print Check shows what is wrong.\n\n"
       "Cancel: nothing is imported."),
    ED_RS("fileMeshYes", fs[ED_FS_MESH_YES], "Import as Mesh"),
    ED_RS("fileMeshNo", fs[ED_FS_MESH_NO], "Cancel"),
    ED_RS("fileImportedMesh", fs[ED_FS_IMPORTED_MESH],
       "Imported %s as a mesh: %s triangles, %s faces, as a group."),
    ED_RS("objUnits", obj_units, "m"),
    ED_RS("objUpAxis", obj_up, "y"),
    ED_RS("stlFormat", stl_format, "binary"),
    ED_RS("density", density, "1.24"),
    ED_RS("densityName", density_name, "PLA"),
    ED_RS("printerBed", bed, "220 x 220 x 250"),
    ED_RS("printers", printers,
       "Generic: 220 x 220 x 250; Prusa MK4: 250 x 210 x 220; "
       "Prusa MINI: 180 x 180 x 180; Prusa XL: 360 x 360 x 360; "
       "Bambu Lab X1, P1: 256 x 256 x 256; Bambu Lab A1: 256 x 256 x 256; "
       "Bambu Lab A1 mini: 180 x 180 x 180; "
       "Creality Ender-3: 220 x 220 x 250"),
    ED_RS("printerItem", printer_item, "%s  (%s x %s x %s mm)"),
    ED_RS("materialLibrary", mat_lib,
       "White FFFFFF, Light Grey C0C0C0, Grey 808080, Charcoal 404040, "
       "Black 202020, Sand E6D2A0, Tan D2B48C, Wood B4823C, "
       "Red C83232, Brick A04030, Orange E8892B, Yellow F0D040, "
       "Olive 808040, Lime 8CC83C, Green 3C9650, Teal 2E9C9C, "
       "Cyan 50C8E6, Sky 78B4E6, Blue 3C64C8, Navy 283C78, "
       "Purple 7848A8, Magenta C850A0, Pink E890B8, Brown 8C5A32"),
    /* version, build date, compiler, build target, system */
    ED_RS("aboutText", about_text,
       "EtchDown %s\n\n"
       "Built %s with %s for %s.\n"
       "System: %s."),
    /* Debug > Graphics Info: its text needs a fixed-width font; "fixed"
       is a very wide one on IRIX 4 */
#if defined(OC_IRIX4)
    ED_RS("infoFont", info_font,
          "-adobe-courier-medium-r-normal--14-*-*-*-m-*-iso8859-1"),
#else
    ED_RS("infoFont", info_font, "fixed"),
#endif
    { "showBed", "ShowBed", XtRBoolean, sizeof(Boolean),
      XtOffsetOf(ed_res, show_bed), XtRImmediate, (XtPointer)True },
    { "showScaleFigure", "ShowScaleFigure", XtRBoolean, sizeof(Boolean),
      XtOffsetOf(ed_res, show_figure), XtRImmediate, (XtPointer)True },
    /* when a frame is too slow to move smoothly: Wireframe while the
       view moves, the faces when it stops */
    { "wireWhileMoving", "WireWhileMoving", XtRBoolean, sizeof(Boolean),
      XtOffsetOf(ed_res, wire_moving), XtRImmediate, (XtPointer)True },
    /* ... to pan or zoom: the last picture moved or stretched, the right
       one when the view stops */
    { "slideWhileMoving", "SlideWhileMoving", XtRBoolean, sizeof(Boolean),
      XtOffsetOf(ed_res, slide_moving), XtRImmediate, (XtPointer)True },
    /* ... and while a tool changes the model (Push/Pull, Move, Rotate,
       Scale, Offset, Paste), the faces when the change ends */
    { "wireWhileEditing", "WireWhileEditing", XtRBoolean, sizeof(Boolean),
      XtOffsetOf(ed_res, wire_editing), XtRImmediate, (XtPointer)True },
    /* the first start on a display times OpenGL, PHIGS and PEX (those in
       this binary and set to auto) against the CPU */
    { "speedTest", "SpeedTest", XtRBoolean, sizeof(Boolean),
      XtOffsetOf(ed_res, speed_test), XtRImmediate, (XtPointer)True },
    /* panels open large, sized from the screen (ed_app_panel_size) */
    { "bigPanels", "BigPanels", XtRBoolean, sizeof(Boolean),
      XtOffsetOf(ed_res, big_panels), XtRImmediate, (XtPointer)False },
    { "autosaveMinutes", "AutosaveMinutes", XtRInt, sizeof(int),
      XtOffsetOf(ed_res, autosave_min), XtRString, "5" },
    ED_RS("fileRecover", fs[ED_FS_RECOVER],
       "EtchDown stopped before the changes to %s were saved.\n"
       "Recover them (autosaved %s)?"),
    ED_RS("fileRecoverYes", fs[ED_FS_RECOVER_YES], "Recover"),
    ED_RS("fileRecoverNo", fs[ED_FS_RECOVER_NO], "Discard"),
    ED_RS("fileRecovered", fs[ED_FS_RECOVERED],
       "Recovered %s.  Save it to keep it."),
    ED_RS("fileAutosaveFailed", fs[ED_FS_AS_FAIL], "Autosave failed: %s"),
    ED_RS("fileNothingSel", fs[ED_FS_NOTHING_SEL],
       "Nothing to export: the selection has no faces."),
    ED_RS("wordOrbit", w_orbit, "Orbit"),
    ED_RS("wordPan", w_pan, "Pan"),
    ED_RS("wordZoom", w_zoom, "Zoom"),
    ED_RS("wordSpin", w_spin, "Spin"),
    ED_RS("wordView", w_view, "View"),
    ED_RS("wordFrame", w_frame, "a frame"),
    ED_RS("wordEdges", w_edges, "edges"),
    /* the 3D mouse (m3d.c, prefs.c): Blender's defaults */
    ED_RS("ndofDevice", ndof_device, "auto"),
    ED_RS("ndofPath", ndof_path, ""),
    ED_RS("ndofMode", ndof_mode, "object"),
    ED_RS("ndofTranslation", ndof_tsens, "4.0"),
    ED_RS("ndofRotation", ndof_rsens, "4.0"),
    ED_RS("ndofDeadzone", ndof_dead, "0.0"),
    ED_RS("ndofZoom", ndof_zoom, "forward"),
    ED_RS("ndofInvertPan", ndof_inv_pan, ""),
    ED_RS("ndofInvertRotate", ndof_inv_rot, ""),
    { "ndofOrbitCenter", "NdofOrbitCenter", XtRBoolean, sizeof(Boolean),
      XtOffsetOf(ed_res, ndof_center), XtRImmediate, (XtPointer)True },
    ED_RS("ndofRotationOff", ndof_hint[ED_NH_ROT_OFF],
          "3D mouse: no rotation."),
    ED_RS("ndofRotationOn", ndof_hint[ED_NH_ROT_ON],
          "3D mouse: rotation again."),
    ED_RS("ndofPanOff", ndof_hint[ED_NH_PAN_OFF],
          "3D mouse: no pan or zoom."),
    ED_RS("ndofPanOn", ndof_hint[ED_NH_PAN_ON],
          "3D mouse: pan and zoom again."),
    ED_RS("ndofDominantOn", ndof_hint[ED_NH_DOM_ON],
          "3D mouse: the strongest axis alone."),
    ED_RS("ndofDominantOff", ndof_hint[ED_NH_DOM_OFF],
          "3D mouse: all axes."),
    ED_RS("ndofSpeed", ndof_hint[ED_NH_SPEED],
          "3D mouse speed: pan and zoom %.2f, rotation %.2f."),
    ED_RS("ndofNone", ndof_hint[ED_NH_NONE], "No 3D mouse found."),
    ED_RS("ndofFlyOn", ndof_hint[ED_NH_FLY], "3D mouse: the camera flies."),
    ED_RS("ndofFlyOff", ndof_hint[ED_NH_MODEL],
          "3D mouse: the model moves.")
};

static int unit_of(const char *s)
{
    static const char *const names[] = { "mm", "cm", "m", "in", "ft" };
    int i;

    for (i = 0; s != NULL && i < 5; i++)
        if (ed_strcasecmp(s, names[i]) == 0)
            return i;
    return -1;
}

void ed_app_quit_cb(Widget w, XtPointer client, XtPointer call)
{
    ed_app *a = (ed_app *)client;

    ED_UNUSED(w);
    ED_UNUSED(call);
    if (ed_file_keep(a))
        a->quit = 1;
}

/* XtAppNextEvent() returns only for an X event, so a quit from a timer
   sends the shell a harmless ClientMessage to end the wait. */
void ed_app_quit(ed_app *a)
{
    XEvent ev;

    a->quit = 1;
    memset(&ev, 0, sizeof ev);
    ev.xclient.type = ClientMessage;
    ev.xclient.window = XtWindow(a->top);
    ev.xclient.message_type = XA_STRING;
    ev.xclient.format = 8;
    XSendEvent(a->dpy, XtWindow(a->top), False, NoEventMask, &ev);
    XFlush(a->dpy);
}

/* usePex, useOpenGL, usePhigs: ED_HW_* */
static int hw_mode(const char *s)
{
    if (s != NULL && strcmp(s, "true") == 0)
        return ED_HW_ON;
    if (s != NULL && strcmp(s, "false") == 0)
        return ED_HW_OFF;
    return ED_HW_AUTO;
}

int ed_app_init(ed_app *a, int *argc, char **argv)
{
    Atom wm_delete;
    Arg args[2];
    const char *req, *for_hw = NULL;
    VisualID id = 0;
    ed_ovvis ov;
    int n;

    a->top = XtAppInitialize(&a->ctx, "EtchDown", NULL, 0, argc, argv,
                             fallback, NULL, 0);
    a->dpy = XtDisplay(a->top);
    a->scr = DefaultScreen(a->dpy);
    ed_prefs_load(a);
    XtGetApplicationResources(a->top, (XtPointer)&a->res, resources,
                              XtNumber(resources), NULL, 0);
    ed_m3d_init(a);

    ed_md_init(&a->model);
    ed_md_init(&a->clip);
    ed_md_init(&a->place);
    a->model.checks = a->checks ? 2 : 1;
    a->nav_wire = a->res.wire_moving != 0;
    a->nav_slide = a->res.slide_moving != 0;
    a->edit_wire = a->res.wire_editing != 0;
    a->face_style = ED_STYLE_SHADED;
    if (a->res.face_style != NULL) {
        if (strcmp(a->res.face_style, "wireframe") == 0)
            a->face_style = ED_STYLE_WIRE;
        else if (strcmp(a->res.face_style, "hiddenLine") == 0)
            a->face_style = ED_STYLE_HIDDEN;
        else if (strcmp(a->res.face_style, "monochrome") == 0)
            a->face_style = ED_STYLE_MONO;
    }
    n = unit_of(a->units != NULL ? a->units : a->res.units);
    a->model.units = n >= 0 ? n : ED_UNIT_MM;
    a->model.prec = a->res.prec >= 0 && a->res.prec <= 6 ? a->res.prec : 1;
    ed_info_density(a->res.density != NULL ? atof(a->res.density) : 0.0,
                    a->res.density_name);
    a->bed = ed_v3_make(0.0, 0.0, 0.0);
    if (a->res.bed == NULL ||
        sscanf(a->res.bed, "%lf x %lf x %lf", &a->bed.x, &a->bed.y,
               &a->bed.z) != 3 || !(a->bed.x > 0.0 && a->bed.y > 0.0 &&
                                    a->bed.z > 0.0))
        a->bed = ed_v3_make(0.0, 0.0, 0.0);

    /* OpenGL, PHIGS and PEX draw only in TrueColor, OpenGL with a back
       and a depth buffer: such a visual for the viewport, when one of
       them can draw there (PHIGS, PEX: when the default is not
       TrueColor) */
    if (a->ogl < 0)
        a->ogl = hw_mode(a->res.use_ogl);
    if (a->pex < 0)
        a->pex = hw_mode(a->res.use_pex);
    if (a->phigs < 0)
        a->phigs = hw_mode(a->res.use_phigs);
    if (a->mono)
        a->ogl = a->pex = a->phigs = ED_HW_OFF;
    if (a->res.big_panels)
        a->big = 1;
    req = a->visual_req;
    if (req == NULL && (a->res.speed_test || a->speedtest))
        ed_speed_pick(a, a->speedtest);
    ed_speed_settle(a);
    if (req == NULL && a->ogl != ED_HW_OFF &&
        (id = ed_og_visual(a->dpy, a->scr, a->ogl != ED_HW_AUTO ? 0 :
                           ed_vis_overlay(a->dpy, a->scr, 0, &ov) ? 2
                                                                  : 1)) != 0)
        for_hw = "OpenGL";
    else if (req == NULL && a->phigs != ED_HW_OFF &&
             (id = ed_ph_visual(a->dpy, a->scr, a->phigs == ED_HW_AUTO
                                ? ED_PEX_AUTO_DEPTH : 1)) != 0)
        for_hw = "PHIGS";
    else if (req == NULL && a->pex != ED_HW_OFF &&
             (id = ed_px_visual(a->dpy, a->scr, a->pex == ED_HW_AUTO
                                ? ED_PEX_AUTO_DEPTH : 1)) != 0)
        for_hw = "PEX";
    if (for_hw != NULL) {
        ed_snprintf(a->hw_vis, sizeof a->hw_vis, "0x%lx",
                    (unsigned long)id);
        req = a->hw_vis;
    }
    ed_vis_choose(a->dpy, a->scr, req, &a->vis);
    if (for_hw != NULL && !a->vis.is_default)
        ed_snprintf(a->vis.why, sizeof a->vis.why, "TrueColor, for %s",
                    for_hw);
    if (a->vis.is_default)
        a->cmap = DefaultColormap(a->dpy, a->scr);
    else
        a->cmap = XCreateColormap(a->dpy, RootWindow(a->dpy, a->scr),
                                  a->vis.visual, AllocNone);
    if (a->verbose)
        fprintf(stderr, "etchdown: viewport visual 0x%lx %s %d-bit, %s\n",
                (unsigned long)a->vis.id, ed_vis_class_name(a->vis.cls),
                a->vis.depth, a->vis.why);

    /* Window-manager close button quits cleanly. */
    n = 0;
    XtSetArg(args[n], XmNdeleteResponse, XmDO_NOTHING); n++;
    XtSetValues(a->top, args, n);
    wm_delete = XInternAtom(a->dpy, "WM_DELETE_WINDOW", False);
    XmAddWMProtocolCallback(a->top, wm_delete, ed_app_quit_cb, (XtPointer)a);

    ed_mainwin_create(a);
    XtRealizeWidget(a->top);
    a->vp = ed_vp_create(a);
    ed_m3d_open(a);
    ed_printer_model(a);
    a->saved = ed_un_state(&a->model.un);
    ed_menus_refresh(a);
    /* typing goes to the Measurements box (ARCHITECTURE 8.3) */
    XmProcessTraversal(a->vcb, XmTRAVERSE_CURRENT);
    if (a->fps_secs > 0.0)
        ed_vp_fps_test(a->vp, a->fps_secs);
    return 1;
}

/*
 * The viewport is a plain X window (it may use a non-default visual, which
 * Motif 1.2 widgets can't), so its events are routed here by hand.
 * XtAppNextEvent still runs Xt timers and inputs while it waits.
 */
void ed_app_run(ed_app *a)
{
    XEvent ev;

    while (!a->quit) {
        XtAppNextEvent(a->ctx, &ev);
        if (a->ndof != NULL && ed_ndof_xevent(a->ndof, &ev))
            continue;
        if (a->vp != NULL && ed_vp_owns(a->vp, ev.xany.window)) {
            if (!ed_menu_took(&ev))
                ed_vp_event(a->vp, &ev);
        } else {
            XtDispatchEvent(&ev);
        }
    }
}

/* One event of a loop waiting for a dialog's answer: the viewport only
   redraws (no tools, no navigation), the 3D mouse is heard only when the
   loop wants its buttons (ndof, a key capture). */
void ed_app_modal_event(ed_app *a, XEvent *ev, int ndof)
{
    if (ndof && a->ndof != NULL && ed_ndof_xevent(a->ndof, ev))
        return;
    if (a->vp != NULL && ed_vp_owns(a->vp, ev->xany.window)) {
        if (ev->type == Expose || ev->type == ConfigureNotify)
            ed_vp_event(a->vp, ev);
        return;
    }
    XtDispatchEvent(ev);
}

/*
 * Big panels (-bigpanels, the bigPanels resource), for a window manager
 * that cannot move or size a window, such as ratpoison: a panel opens a
 * third as wide as the screen (a wide one half), nearly as tall.  The
 * root window's size is asked each time: the screen of an X server in a
 * window (Xsdl -resizeable) follows that window.  Called before a panel
 * is managed; 1 if it set the size.
 */
int ed_app_panel_size(ed_app *a, Widget dlg, int wide)
{
    Window root;
    int x, y;
    unsigned int w, h, bw, depth;
    Arg args[3];

    if (!a->big || !XGetGeometry(XtDisplay(dlg),
                                 RootWindowOfScreen(XtScreen(dlg)), &root,
                                 &x, &y, &w, &h, &bw, &depth))
        return 0;
    XtSetArg(args[0], XmNwidth, (Dimension)(w / (wide ? 2 : 3)));
    XtSetArg(args[1], XmNheight, (Dimension)(h - h / 10));
    XtSetArg(args[2], XmNresizePolicy, XmRESIZE_NONE);
    XtSetValues(dlg, args, 3);
    return 1;
}

void ed_app_close(ed_app *a)
{
    ed_autosave_end(a);
    ed_m3d_close(a);
    if (a->vp != NULL)
        ed_vp_destroy(a->vp);
    a->vp = NULL;
    ed_md_free(&a->model);
    ed_md_free(&a->clip);
    ed_md_free(&a->place);
    if (!a->vis.is_default)
        XFreeColormap(a->dpy, a->cmap);
    XtDestroyApplicationContext(a->ctx);
}

/* A label's string for text, cut at a word and ended with "..." when
   it is wider than the label: a status line must not run into the
   Measurements box. */
static XmString fit(Widget w, const char *text)
{
    XmString s = XmStringCreateLocalized((char *)text);
    XmFontList fl = NULL;
    Dimension wd = 0, mw = 0, ml = 0;
    Arg args[4];
    char buf[512];
    size_t l;

    XtSetArg(args[0], XmNfontList, &fl);
    XtSetArg(args[1], XmNwidth, &wd);
    XtSetArg(args[2], XmNmarginWidth, &mw);
    XtSetArg(args[3], XmNmarginLeft, &ml);
    XtGetValues(w, args, 4);
    if (fl == NULL || wd <= 2 * mw + ml + 8 ||
        XmStringWidth(fl, s) <= (Dimension)(wd - 2 * mw - ml))
        return s;
    ed_strlcpy(buf, text, sizeof buf);
    for (l = strlen(buf); l > 0;) {
        while (l > 0 && buf[l - 1] != ' ')
            l--;
        while (l > 0 && strchr(" .,;:", buf[l - 1]) != NULL)
            l--;
        if (l == 0)
            break;
        ed_strlcpy(buf + l, "...", sizeof buf - l);
        XmStringFree(s);
        s = XmStringCreateLocalized(buf);
        if (XmStringWidth(fl, s) <= (Dimension)(wd - 2 * mw - ml))
            break;
    }
    return s;
}

/* The hint, after the breadcrumb when a group is open (UX_SPEC 9.2). */
void ed_app_hint(ed_app *a, const char *text)
{
    XmString s;
    XEvent ev;
    Arg args[1];
    char buf[512];
    size_t l;

    if (a->hint == NULL)
        return;
    ed_md_path_text(&a->model, a->res.path_model, a->res.path_group,
                    a->res.path_sep, buf, sizeof buf);
    if (buf[0] != '\0') {
        l = strlen(buf);
        ed_strlcpy(buf + l, "    ", sizeof buf - l);
        l = strlen(buf);
        ed_strlcpy(buf + l, text, sizeof buf - l);
        text = buf;
    }
    s = fit(a->hint, text);
    XtSetArg(args[0], XmNlabelString, s);
    XtSetValues(a->hint, args, 1);
    XmStringFree(s);
    /* Xt clears the label now and Motif draws the text at the Expose
       that follows.  A view that keeps moving draws its next frame
       first: the line was blank for that long, each time the frame
       rate changed.  Take the label's own Expose at once. */
    if (XtIsRealized(a->hint)) {
        XSync(a->dpy, False);
        while (XCheckWindowEvent(a->dpy, XtWindow(a->hint), ExposureMask,
                                 &ev))
            XtDispatchEvent(&ev);
    }
}
