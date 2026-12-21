# HD cut scenes

The intro, the "meanwhile" scenes and the finales keep their original order, timing, texts, music, voices and sounds.
In the HD look (F8, also switchable while a cut scene runs) every classic picture can be replaced by a painted HD
picture. A missing picture is drawn classic, so a clip can be delivered on its own.

## Files

One folder per clip below `data/hd/cutscenes/`, named after the first original file in lowercase without extension:

| Clip | Original | Used in |
|---|---|---|
| intro1, intro2, intro3, intro9, intro10, intro11, intro4, intro6, intro7a (7A+7B), intro8a (8A+8B+8C), intro5 | INTRO*.WSA | Intro |
| threehouses | (black in the original, 80 frames) | Intro, "Now three Houses fight" |
| meanwhil | MEANWHIL.WSA, 6 stills | Meanwhile |
| efinala, efinalb | Emperor talking / shocked (2 frames) | Meanwhile, finales |
| hfinala, hfinalb (B+C), afinala, afinalb, ofinala (A+B+C), ofinald | house finales | Finale |
| bigplan, mapplan_harkonnen / mapplan_atreides / mapplan_ordos (or one mapplan) | BIGPLAN.CPS, MAPPLAN.CPS | Finale |

Inside a folder (all optional, but at least `base` or `frame_000`):

- `base.png` or `base.jpg`: the picture, 2560x1600 (16:10). It always fills the classic 640x400 screen area (even where the
  original animation is only a low strip). A wider picture (e.g. 2844x1600 = 16:9) is allowed: it keeps the height
  of 400 and fills more of a wide screen. JPEG for pictures without transparency.
- `frame_000.png`, `frame_001.png`, ... (or .jpg), numbered without gaps: animation frames drawn on top of `base`
  (full size, or only the part given in `[Overlay]`). The HD frames are spread evenly over the classic frames,
  so 4 key frames for a 60-frame WSA are fine; the clip still lasts as long as the original.
  For stills (threehouses, bigplan, mapplan_*, which have no WSA frames) the frames run over the time the still is held
  (`Map=` then has one entry per held frame of 100 ms).
- `clip.ini`:

```ini
[Clip]
Map=0,0,1,1,2,1,0      ; optional: HD frame for every classic frame (lip sync); missing = spread evenly
Blend=1                ; cross fade between neighboring HD frames (key frames)
Loop=1                 ; frames loop on their own clock (drifting sand, flicker) instead of following the classic frames
FPS=8                  ; speed of that loop
                       ; ([Playback] is accepted as another name of [Clip])

[Overlay]              ; frames only cover this part of the base picture (picture pixels), e.g. a mouth
X=960
Y=700
W=640
H=400

[Camera]               ; slow camera move over the picture, by time since the clip is first shown
Start=0.5,0.5,1        ; center x, center y (0..1 of the picture), zoom (1 = whole picture)
End=0.6,0.4,1.3
Duration=6000          ; ms

[Loop1]                ; layer with its own clock (fire, smoke, dust, blinking lights); up to [Loop8]
Name=fire              ; files fire_000.png, fire_001.png, ...
X=1100
Y=500
W=400
H=400
FPS=12
Additive=1             ; 1 = glow (added), 0 = normal alpha
```

Keep the bottom fifth calm: the subtitles run over it (the game adds a soft dark shade there). Textures are loaded on first use; at most three clips stay
loaded at once. A full-size frame costs 16 MB of video memory, so long animations should use `[Overlay]` or few key frames.

## Test

`dunelegacy --test-cutscene=intro`, `--test-cutscene=meanwhile,HOUSE,1|2` (after mission 4 or 8),
`--test-cutscene=finale,HOUSE` (0 Harkonnen, 1 Atreides, 2 Ordos). Needs the original data files.
A pack of numbered test pictures (no original content) is made by a small script in the project files
(`zwischensequenzen/make_testbilder.py`).
