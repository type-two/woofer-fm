# WOOFER

WOOFER is a bass synth for the M-VAVE FM-1 that is a dog. It has one voice, built the way a dog makes sound, and
a walk of sixteen steps that plays it: notes, howls that slide from one note into the next, and barks that hit
harder. Every control is something from a dog's world. The lead sets how long a howl takes, the treats how loud
a bark is, the tail the wobble in the voice.

![WOOFER's walk screen: a path of sixteen pillars of earth, as tall as their notes are high, and a dog standing on the first](manual/img/walk.png "WOOFER on the FM-1's screen")

This is version {{VERSION}}. You install it at your own risk, and the installer can put M-VAVE's own firmware back.

**Which firmware does my FM-1 need first?** We recommend M-VAVE's own version 016, the current one: that is what this was installed over and tested on. If yours is older, update it first with M-VAVE's M-UPGRADE. Older versions may well work, but we haven't tried them. After that, updates and the other Monster Robot Soft firmwares install straight over each other.

- [Try it in the browser](emu/). It runs the same code as the FM-1, with sound, so you don't need one.
- [Install](install/) it from Chrome or Edge, with the FM-1 connected by USB.
- The [Manual](manual/) explains the screens, the walk, saving and MIDI.
- [Download {{PKG}}](firmware/{{PKG}}) to use the command-line installer: `python3 tools/fm1_install.py {{PKG}}`.
- Made by Monster Robot Soft. The [source](https://github.com/type-two/woofer-fm) is under Apache-2.0: use it and change it as you like, and keep the credit. It is built on [fm1-base](https://github.com/charlesvestal/fm1-base) by Charles Vestal and felucca-bsp by Leo Kuroshita (MPL-2.0).

M-VAVE and FM-1 are trademarks of their owners. WOOFER is not affiliated with M-VAVE.
