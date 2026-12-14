# Map Properties: Links tab

Add a `Links` tab to `MapPropertiesDialog` with two combos writing `NEXT_LEVEL_UUID` / `CHUTE_LEVEL_UUID`.

## Files

- `src/mainwindow.h` — add `CMapFile *mapFile() { return &m_doc; }` next to `activeStack()`.
- `src/mapprops.h` — tab enum gains `TAB_LINKS`; members `m_cbNextLevel`, `m_cbChuteLevel`; helper `populateLevels()`.
- `src/mapprops.cpp`
  - `setupUI()`: "Links" tab (after Messages), `QFormLayout` rows `Next Level:` / `Chute Level:`.
  - `populateLevels()`: index 0 = blank (`itemData = ""`); loop `mapFile()->at(i)`, skip levels with empty `STATE_UUID`, item text `"%1- %2"` (1-based map number, title), `itemData = uuid`. No-op when `m_mainWindow` is null.
  - `loadFromMap()`: select item whose data equals `states.getS(NEXT_LEVEL_UUID)` / `getS(CHUTE_LEVEL_UUID)`; non-empty stored UUID with no match → append `"<uuid> (missing)"` item and select it.
  - `applyChanges()`: `newStates.setS(NEXT_LEVEL_UUID / CHUTE_LEVEL_UUID, combo->currentData().toString())`. Blank = `""` clears the state.

Undo/redo free via existing `MapPropertiesCommand(StatesAndTitle)` diff. No CMake changes.
