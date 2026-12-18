# Assets

Art for the local map (Phase 5V). The game runs without any of it: anything without art is drawn in flat colours.

## Layout

```text
assets/
  local_art.txt          sprite table: game things -> areas of PNG files (see below)
  CREDITS.md             every pack in use: author, source, licence
  <pack>/ASSET_INFO.json licence record of one pack (agent.MD section 31)
  <pack>/...             only the PNG files the table uses, with the pack's own folder names
  _incoming/             downloaded packs before they are sorted (ignored by git)
```

## Rules

- Licences must be **CC0 or public domain**. CC-BY only after agreeing to keep its attribution. "Free" does not mean
  free for commercial use: check every pack on its own page.
- Every pack has an `ASSET_INFO.json` (author, source, licence, download date, asset type, tags) and a line in
  `CREDITS.md`.
- Never take images from search engines or other places with unclear licences.
- Commit only the files `local_art.txt` uses, not whole packs.

## The sprite table

One sprite per line: `<key> <png> <x> <y> <w> <h> [frames <n> <dx> <dy>]`. The PNG path is relative to this folder
and is double-quoted if it has spaces. `#` starts a comment. An animation's frame i is at (x + i * dx, y + i * dy).
F12 in the game's local map reloads the table and images, so sprites can be adjusted while the game runs.
Problems such as a missing file or an area off the image are logged and the entry is skipped.

| Key | Drawn as |
|-----|----------|
| `floor.<material>` | one tile (2 m) of floor |
| `wall.<material>`, `door.<material>` | the middle band of the sprite along the wall's edge |
| `roof.<material>` | a translucent roof over each tile of a room |
| `furniture.<kind>[.<facing>]` | the piece's footprint; the facing's sprite, else the general one |
| `good.<good>` | goods in stockpiles, ground piles and settlers' loads |
| `crop.<stage>` | one tile of a field |
| `settler.<n>.walk.<facing>` | a settler of look n (0, 1, 2, ...), one tile tall, walk frames (south is required) |
| `settler.<n>.sleep` | look n asleep (optional) |

Names: materials `timber wattle_and_daub rough_stone packed_earth wood_plank thatch`; furniture `bedroll bed
double_bed table chair storage_chest shelf cooking_hearth workbench altar`; goods `wood stone clay thatch food`;
crop stages `fallow growing ripe`; facings `north east south west`.

Check the result headless with `olam_generate --seed 12345 --size 1024x512 --local forest --simulate 3 --png
build\camp.png`, which renders the camp as the game draws it.
