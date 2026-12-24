# Wheel Dock source archive

This branch preserves the complete local Wheel Dock source and the taskbar
appearance settings used for development. The single-file distribution is on
the [wheel-dock branch](https://github.com/Hhwtbhacker/windhawk-mods/blob/wheel-dock/mods/wheel-dock.wh.cpp).

The local variant was developed by Hhwtbhacker with ChatGPT assistance on
2026-12-24. It derives from Windows 11 Taskbar Styler 1.10 by m417z and
retains the original credits, built-in themes, documentation, and the original
theme usage statistics code. It is distributed under GPL-3.0-only. See COPYING.

* `wheel-dock.wh.cpp` contains the full local implementation with the theme catalog.
* `dock.inc` is the embedded Dock implementation, extracted for review.
* `dock-settings.json` contains the appearance settings and fixed button count.
* The Python tests cover layout bounds, separator visibility and easing.
  Run each from this directory with Python 3 and g++.

For installation, use the single-file distribution. It embeds the appearance
settings and omits unrelated themes and the stats timer. Enable only one
taskbar styler at a time. The dock expects a centered Windows 11 taskbar with
combined buttons on an x64 system.
