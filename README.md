# EtchDown

SketchUp look alike 3D modeler for Vintage Unix Workstations. With focus on 3D printing.

Use your vintage CAD workstation for modern 3D print modeling!

Push/Pull

<img src="img/pushpull.gif" width="472" alt="Push/Pull">

HP-UX 9

![HP-UX 9](img/hpux.png)

AIX 4.3.3

![AIX 4.3.3](img/aix.png)

IRIX 5.3

![IRIX 5.3](img/irix.png)

## Platforms

| Platform | CPU | Graphics acceleration |
|---|---|---|
| HP-UX 9, 10.20, 11.x | PA-RISC | PEX 5.1, HP-PHIGS (HP-UX 9, 11), OpenGL (HP-UX 11) |
| HP-UX 11.31 | Itanium | OpenGL |
| AIX 3.2 to 7.1 | POWER | OpenGL, IBM GL 3.2 (AIX 3.2, 4.x) |
| IRIX 4.0.5, 5.3, 6.5 | MIPS | IRIS GL, OpenGL (IRIX 5.3, 6.5) |
| OSF/1 3.2, Digital UNIX 4.0, Tru64 5.1 | Alpha | none |
| SunOS 4.1 | SPARC | none |
| Solaris 7 to 10 | SPARC | OpenGL, XGL (Solaris 7, GX boards) |

Binaries are on the [Releases](https://github.com/tenox7/etchdown/releases) page.
For IRIX 6.5 there is an inst package, `etchdown-irix-6.5-<version>.tardist` (`make irix6dist`): it installs `/usr/bin/etchdown` with its desktop icon, on the Icon Catalog's Applications page.

## FAQ

### Is EtchDown reverse-engineered SketchUp?

No, it's entirely new code, written from scratch. It only looks like SketchUp.

### Does the SketchUp company have a patent on this?

The push/pull patent, [US 6,628,279](https://patents.google.com/patent/US6628279B1/en), expired on 2021-05-06. Some later SketchUp patents are still in force. EtchDown does not use what they claim.

### Does it open .skp files?

Not directly. It imports STL, 3MF and OBJ, and exports these and glTF. You can use [OpenSKP](https://github.com/iamahsanmehmood/openskp) to convert SKP to STL.

### Does it work with a Spaceball or SpaceMouse?

Yes. A 6DOF device moves the view as it does in Blender: the cap moves the model, buttons go to Fit, Top, Front and the other views.
Camera > 3D Mouse Flies the Camera switches to flying the camera instead; any device button can be bound to it in Edit > Preferences > Keys and Buttons.
It is read through spacenavd, the Magellan X protocol, or the X Input device on IRIX.
Settings are in Edit > Preferences and are saved in `~/.etchdown/settings`; the resources are listed in `app-defaults/EtchDown`.

### Can I change the keys and mouse buttons?

Yes, in Edit > Preferences > Keys and Buttons. Every menu command, the view navigation drags, the wheel and the 3D mouse's buttons can each have two shortcuts.
Pick the modifiers and the key from the menus, or press Capture and then the keys or button.
A shortcut another action has moves over after you confirm it.
Start from one of three presets: EtchDown (SketchUp's keys), Blender or Maya.
Only what differs from the preset is saved, as `key.<action>` lines in `~/.etchdown/settings`; the menus show the shortcuts in use.

### Will it run on modern operating systems?

Potentially. EtchDown is intentionally written for old school Unix workstations. Uses X11 and Motif. If your OS has these - great! For MacOS I added an app that has pre-packaged Xsdl+Etchdown.

### Whats up with the banana?

[Banana for Scale](https://en.wikipedia.org/wiki/Fiducial_marker#%22Banana_for_scale%22).

## License

Apache 2.0. See [LICENSE](LICENSE).
