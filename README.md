# AutoTame

Automatic vocal resonance tamer (VST3). It listens to a vocal, works out what needs fixing the same way Vox Check does, and then fixes it itself with clean dynamic EQ cuts. No presets to import.

## How to use

1. Put AutoTame on the vocal track, early in the chain (before compression).
2. Pick how to learn:
   - **WHOLE SONG**: one click. In REAPER it reads this track's audio straight away (no playback needed) and learns the whole song in a few seconds. In other hosts, or if the track can't be read, press play and let the song run: it stops by itself when playback stops. Every 30-second section is judged on its own too, so a resonance that only shows up in one part is still caught.
   - **LEARN**: starts over. Play a part of the vocal, then press **STOP LEARNING**.
   - **ADD SECTION**: learn another part and add its corrections to the ones you already have (nothing is lost).
3. The bands it found show up in the list on the right (up to 10), each with an on/off switch. Right-click a band (in the list or on the graph) to remove it.
4. Adjust **AMOUNT** to taste. 100% brings each problem back to normal.

## What it finds and fixes

| Band | What it is | How it cuts |
|---|---|---|
| Boxy on D4 (for example) | A resonance that only lights up when a sung note puts a harmonic on it | Follows the sung note: it cuts exactly that harmonic, only while those notes are sung |
| Room resonance | A fixed boost from the room or mic position, on every note | Mostly steady cut |
| Harshness | The 2-4 kHz ear-fatigue area | Only when it spikes |
| Sibilance | S and T sounds above about 6.6 kHz | Only on the spikes |
| Low cut | Rumble below the lowest sung notes | Static 12 dB/oct high-pass |

## Controls

- **AMOUNT** (0-150%): how hard it corrects. Every band also has its own limit.
- **SPEED**: Smooth, Normal or Fast.
- **KEEP LEARNING**: keeps adapting slowly (to roughly the last 40 seconds).
- **LOW CUT**, **AUTO GAIN** (makes up the level the cuts remove, up to +6 dB), **OUTPUT**.
- **DELTA**: hear only what AutoTame removes. The headphones icon on each band plays only what that band removes.
- **SAVE PROFILE / LOAD PROFILE**: reuse what it learned on other takes from the same singer and room.

## Why it stays clean

- The filters never change their settings while they work. Each cut is a fixed band-pass mixed back in with a moving gain, so nothing inside the filter gets disturbed. That is what makes most dynamic EQs crackle when pushed.
- Low bands move slowly, and only the sibilance band moves fast.
- A 5 ms look-ahead (compensated automatically by the DAW) lets cuts start smoothly.
- Detection is relative (a band compared to its surroundings), so a louder input does not make it cut harder.
- No saturation anywhere.

## Building

GitHub Actions builds the Windows VST3 on every push (see the Actions tab, or the "latest" release).
