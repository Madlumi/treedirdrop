# folderbox

Version: 1.1.43

Folder-only visual sorter.

## Build

Requirements:
- SDL2 dev headers
- SDL2_ttf dev headers
- pthread (glibc)

```sh
make
```

## Run

```sh
./folderbox
```

Drag files from Thunar (or any file manager) onto a folder rectangle to move.

Top bar:
- `<` back
- `=` dedupe/rename mode (default)
- `!` overwrite mode
- `>_` open terminal at current root
- editable root path and depth

Font path is hardcoded:

```text
res/font/Mx437_EverexME_5x8.ttf
```
