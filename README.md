# Galena

Galena is a small character that lives on the Windows desktop and gives a Claude session a face and a voice: a boxy
screen head on four legs, with one eye and a green line for a mouth. A session says a line with a mood; Galena speaks
it aloud in its own voice while the body acts it, and the green line moves with the sound.

![Galena's moods](docs/moods.png)

| Piece | Role |
|---|---|
| `body/` | `galena.exe`, the body: a native C++ program that draws Galena in a transparent, always-on-top window, plays recordings, and takes commands on a named pipe |
| `python/galenaClient` | The pipe client (`body.py`), the voice (`voice.py`: ElevenLabs, with every line kept on disk) and saying a line (`speech.py`) |
| `python/galenaMcp` | The `galena` MCP server |

## Tools

| Tool | Does |
|---|---|
| `say(text, mood)` | speaks a line (at most 800 characters) in Galena's voice while the body acts the mood; returns at once with the line's length. A line said while another plays waits its turn |
| `setMood(mood)` | sets the mood the body rests in between lines |
| `gesture(name)` | plays one short movement |
| `stopSpeaking()` | cuts off the line being spoken and drops the lines waiting behind it |
| `restartBody()` | starts the body, or replaces a running one with the build now on disk; it comes back where it was |
| `reloadGalena()` | restarts these tools on the code now on disk and reports which were added, removed or changed |

Moods: neutral, pleased, amused, dry, curious, worried, sorry, excited, sleepy. Gestures: nod, tilt, hop, tap, shake.

## Reloading

Neither half needs Claude Code restarted while it is being worked on.

- **Tools:** Claude Code starts a small front (`galenaMcp/front.py`) that keeps the connection and passes each call to a
  worker running the tools. `reloadGalena` swaps the worker for one running the code on disk; a worker that fails to
  start leaves the running one in place.
- **Body:** Windows will not let a build overwrite a program that is running, so the body runs from a copy,
  `%LOCALAPPDATA%\Programs\Galena\galena.exe`. `restartBody` stops the body, copies `body\build\Release\galena.exe`
  over it and starts it again. The body keeps its place on the desktop in `%LOCALAPPDATA%\galena\place.txt`.

## Body

Windows 10 or 11, built with Visual Studio 2022 (the C++ desktop workload, which brings CMake). It uses only the
Windows SDK. From this folder:

```powershell
$visualStudio = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
$cmake = "$visualStudio\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake -S body -B body\build -G "Visual Studio 17 2022" -A x64
& $cmake --build body\build --config Release
```

`galena.exe` starts Galena at the bottom right of the desktop, or where it was last left. Drag it to move it;
right-click it to quit. Clicks pass through the empty space around it, and it never takes the foreground. One body
answers on a pipe; a second one started on the same pipe says so and exits.

| Option | Does |
|---|---|
| `--scale <0.2-3>` | size; 0.6 by default, times the display's scaling |
| `--pipe <name>` | the pipe to answer on; `galena` by default |
| `--place <file>` | where the body keeps its place on the desktop; `%LOCALAPPDATA%\galena\place.txt` by default. A place off every screen gives way to the bottom right |
| `--silent` | plays silence of each line's length, so the body acts without sound |
| `--hidden` | shows no window |
| `--render <file.png> [--mood <mood>] [--level <0-1>] [--seconds <n>]` | writes one still picture and exits; `--level` opens the mouth as speech of that loudness would |

### Commands

The body takes one command per line (UTF-8) on `\\.\pipe\galena` and answers each with one line, `ok` (and a value) or
`error <reason>`.

| Command | Answer | Does |
|---|---|---|
| `vocabulary` | `ok moods=<names> gestures=<names>` | every mood and gesture the body knows, comma separated |
| `status` | `ok mood=<resting mood> speaking=<0 or 1> queued=<lines waiting>` | |
| `mood <name>` | `ok` | sets the resting mood |
| `gesture <name>` | `ok` | plays a movement |
| `say <mood> <path>` | `ok <milliseconds>` | plays a WAV file (16-bit mono PCM, 8 to 48 kHz) acting the mood, after any line already playing |
| `stop` | `ok` | cuts off the line and drops the queue |
| `where` | `ok <left> <top>` | the body's place on the desktop, in pixels |
| `move <left> <top>` | `ok` | moves the body and keeps the place |
| `quit` | `ok` | closes the body |

## Voice

Galena's voice is an ElevenLabs designed voice (`voice.py` holds its ID and the model). The API key is the OpenBao
secret `services/elevenlabs/api`, field `apiKey`. A mood adds a delivery tag to the text sent, such as `[deadpan]` for
dry. Each line is kept as a WAV file under `%LOCALAPPDATA%\galena\speech`, named by a hash of the voice, the model and
the words with their delivery, so a line said before in the same mood plays again without ElevenLabs.

## Setup

With Python 3.14, from this folder (`facetClient`, which reads OpenBao, comes from the `mcps` repository):

```powershell
python -m venv .venv
.venv\Scripts\python.exe -m pip install -e <mcps checkout>\facet
.venv\Scripts\python.exe -m pip install -e .
```

Tests (the network and OpenBao stood in for; the real body, hidden and silent, on pipes of its own):

```powershell
cd python
..\.venv\Scripts\python.exe -m unittest discover -s tests -p "test*.py"
```

Registered for Claude Code for this folder alone (local scope), so one session, started here, holds the voice and
other sessions message it. From this folder:

```powershell
claude mcp add --scope local galena -- "$PWD\.venv\Scripts\python.exe" -m galenaMcp
```

## Local tuning

`CLAUDE.local.md`, `.claude/settings.local.json` and `local/` are ignored by git. They are where a machine keeps its
own tuning for the session that speaks as Galena: the persona, when it speaks, and the context it needs. A clone
starts without them.
