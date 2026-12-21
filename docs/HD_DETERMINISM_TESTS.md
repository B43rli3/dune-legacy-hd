# HD look, network games and savegames

The HD look only changes how the game is drawn. Sand storms, light, effects, the zoom animation and the
F8 switch between HD and classic must never change the simulation, otherwise an HD player and a classic
player in the same network game run out of sync. These test switches check that.

## Same game, different look

```
dunelegacy --window --test-map=<map.ini> --test-seconds=90 --test-savegame=<out.dls> [--test-storm]
```

The map always starts with the same random seed. After `--test-seconds` of game time the game is saved
and closed. Run it once with `HD Graphics = false` and once with `HD Graphics = true` in the `[Video]`
section of the settings (optionally with `--test-storm`, or pressing F8 during the run): the files must be
equal, except for the saved position of the view (`ScreenBorder::save`, near the end of the file).

## Old savegames

`--test-map` also takes a `.dls` savegame. The game continues from there, saves after `--test-seconds`
and closes. A savegame of Dune Legacy 0.99 loaded in classic and in HD must give equal files.

## Network game on one computer

```
dunelegacy --window --PlayerName=Host --test-host=<map.ini> --test-seconds=90 --test-savegame=host.dls
dunelegacy --window --PlayerName=Guest --ServerPort=28748 --test-join=localhost:28747 --test-seconds=90 --test-savegame=guest.dls
```

The host opens a LAN game on the map and starts it two seconds after the guest has joined. Both save at
the same game cycle. One can play HD and the other classic. The two files differ only in the remembered
radar colors of fogged tiles (`Tile::fogColor`), which every player keeps for their own view; everything
else must be equal.

Results on 2026-12-21 (Windows, 128x128 map with 130 structures and 352 units): classic, HD, HD with
sand storm and HD with F8 switches gave equal savegames; a 0.99 savegame continued equally in classic and
HD; a network game with an HD host and a classic guest stayed in sync for 240 s of game time, F8 on both
sides included.
