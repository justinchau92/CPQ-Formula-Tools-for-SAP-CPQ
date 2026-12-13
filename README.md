# CPQ Formula Tools for Notepad++

A Notepad++ plugin that makes **SAP CPQ formulas** readable. It formats nested `[IF]{...}{...}[ENDIF]` blocks, shows the formula as a clickable tree, and checks for unbalanced brackets.

## Before / after

**Before** (copied out of CPQ):

```
[IF]([EQ](<*CTX( Quote.CustomField(QT_ORDER_TYPE) )*>,RENTAL)){[IF](<* ApprovalRequired *>){0}{[IF]([EQ](<*CTX( Quote.Total.Amount.Display )*>,0.00)){0}{1}[ENDIF]}[ENDIF]}{[IF]([AND](<* ApprovalRequired *>,[EQ](<*CTX( Quote.CustomField(QT_MANAGER_APPROVAL) )*>,))){0}{ ...
```

**After** running *Format formula*:

```
[IF]([EQ](<*CTX( Quote.CustomField(QT_ORDER_TYPE) )*>,RENTAL)){
    [IF](<* ApprovalRequired *>){0}{
        [IF]([EQ](<*CTX( Quote.Total.Amount.Display )*>,0.00)){0}{1}[ENDIF]
    }[ENDIF]
}{
    [IF]([AND](<* ApprovalRequired *>,[EQ](<*CTX( Quote.CustomField(QT_MANAGER_APPROVAL) )*>,))){0}{
        [IF]([EQ](<*CTX( Quote.CustomField(QT_SHIP_INTERNATIONAL))*>,YES)){
            [IF]([NEQ](<*CTX( Quote.CustomField(QT_SHIPPING_COST))*>,0.00)){
                [OR](
                    [AND](
                        [IF]([GT](<*CTX( Quote.CustomField(QT_EQUIPMENT_QTY) )*>,0)){1}{0}[ENDIF],
                        [NEQ](<*CTX( Quote.CustomField(QT_PromoExpired) )*>,Yes),
                        [NEQ](<*CTX( Quote.CustomField(QT_HAS_EQUIPMENT) )*>,FALSE)
                    ),
                    [EQ](<*CTX( Quote.CustomField(QT_ACCESSORY_ONLY) )*>,Yes)
                )
            }{0}[ENDIF]
        }{
            ...
        }[ENDIF]
    }[ENDIF]
}[ENDIF]
```

## Commands

All commands are under **Plugins → CPQ Formula Tools**. Each one works on the selection, or on the whole file if nothing is selected.

| Command | What it does |
|---|---|
| **Format formula** | Indents `[IF]` / THEN / ELSE blocks and breaks long function calls onto separate lines. Short expressions stay on one line. |
| **Compact formula (one line)** | Removes the line breaks again. Run this before pasting the formula back into CPQ. |
| **Show formula tree** | Opens a tree of IF → Condition / Then / Else, functions, arguments and `<* *>` tags. Clicking a node selects that part of the formula in the editor. |
| **Validate formula** | Checks for missing `)`, `}`, `*>` or `[ENDIF]` and moves the cursor to the problem. |

Format only adds line breaks and indentation, and Compact removes exactly those, so `Compact(Format(x))` returns your original formula. Indentation follows your Notepad++ tab settings. **Ctrl+Z** undoes either command.

To add a keyboard shortcut, go to **Settings → Shortcut Mapper → Plugin commands**.

## Install

1. Download `CpqFormula.zip` from the [Releases](../../releases) page.
2. Close Notepad++.
3. Unzip it so the DLL ends up at
   `C:\Program Files\Notepad++\plugins\CpqFormula\CpqFormula.dll`
   (the folder name must match the DLL name).
4. Start Notepad++.

This plugin is built for **64-bit** Notepad++, which is the default install. If Windows blocks the DLL, right-click it → Properties → tick **Unblock**.

## Build from source

You can cross-compile on Linux (or WSL) with MinGW-w64:

```bash
sudo apt-get install g++-mingw-w64-x86-64
./build.sh          # produces build/CpqFormula.dll
```

To run the formatter tests (with a native g++):

```bash
g++ -std=c++17 -o build/test_format test/test_format.cpp
./build/test_format test/sample-formula.txt
```

The formula parser and formatter are in `src/CpqCore.h`, which has no Windows dependencies. The Notepad++ and Win32 parts are in `src/CpqPlugin.cpp`.

Every push builds the DLL with GitHub Actions. Publishing a release on GitHub (Releases → Draft a new release) builds the DLL and attaches `CpqFormula.zip` to that release.

## License

GPL-3.0. The bundled Notepad++ plugin headers (`PluginInterface.h`, `Notepad_plus_msgs.h`, `menuCmdID.h`) are GPL-3.0, from [npp-plugins/plugintemplate](https://github.com/npp-plugins/plugintemplate). `Scintilla.h` and `Sci_Position.h` are from Scintilla, under the Scintilla license.

SAP and SAP CPQ are trademarks of SAP SE. This project is not affiliated with SAP.
