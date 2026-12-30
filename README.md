# numkit/m_ui

[![License: 0BSD](https://img.shields.io/badge/License-0BSD-blue.svg)](LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://en.wikipedia.org/wiki/C%2B%2B20)

Programmatic App Designer UI toolkit module (`ui*`) for **[NumKit](https://github.com/numkit/numkit)** `.m` scripts, built on `numkit::graphics` UI DOM nodes and [`keel`](https://github.com/keelcpp/keel) with zero STL.

---

## SAST Tools

[![PVS-Studio](https://img.shields.io/badge/PVS--Studio-SAST%20Verified-01a8e5?style=for-the-badge)](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source)

[PVS-Studio](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source) - static code analyzer for Enterprise (C, C++, C#, Go, and Java) and Web (JS and TS) development.

---

## Features

- **Containers & Responsive Grid Layout**: `uifigure`, `uigridlayout`, `uipanel`, `uitabgroup`, `uitab`, `uibuttongroup`, `uiaxes`.
- **Interactive Controls**: `uibutton` (`'push'` and `'state'`), `uitogglebutton`, `uilabel`, `uihyperlink`, `uihtml`, `uicheckbox`, `uiradiobutton`, `uiswitch` (`'slider'`, `'toggle'`, `'rocker'`), `uislider` (scalar & `'range'`), `uispinner`, `uieditfield` (`'text'` & `'numeric'`), `uitextarea`, `uidropdown`, `uilistbox`, `uilamp`, `uiimage`.
- **Data Views, Menus, Toolbars & Dialogs**: `uitable` (numeric matrices, cell arrays, `table`), `uitree`, `uitreenode`, `expand`, `collapse`, `uimenu`, `uicontextmenu`, `uitoolbar`, `uipushtool`, `uitoggletool`, `uialert`, `uiconfirm`, `uiprogressdlg`, `uiwait`, `uiresume`, `exportapp`.
- **Typed Callback Event Payloads**: Structured `src, event` callback dispatch for `ButtonPushedFcn`, `ValueChangedFcn`, `ValueChangingFcn`, `SelectionChangedFcn`, `CellEditCallback`, `CellSelectionCallback`, `MenuSelectedFcn`, `ClickedFcn`, and `CloseRequestFcn`.
