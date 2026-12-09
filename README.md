# Debug Mini

Debug Mini is a portable USB debug probe based on the HPM5321ICB1. Revision 1.0 uses a JLCFA K30 enclosure and a 30-pin expansion connector.

## Project layout

- `library/` contains the project's KiCad symbols, footprints and STEP models.
- `boards/core/` contains the main board project.
- `cmake/kicad_board.cmake` defines the board build targets.

## Build the board files

```sh
cmake -S boards/core -B boards/core/build -G Ninja
cmake --build boards/core/build --target erc drc pdf step production
```
