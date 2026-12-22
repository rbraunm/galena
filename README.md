# Galena

Galena is a small character that lives on the Windows desktop and gives a Claude session a face and a voice: a boxy
screen head on four legs, with one eye and a line of light for a mouth. A session says a line with a mood; Galena
speaks it aloud in its own voice while the body acts it, and the line moves with the sound. Galena also keeps that
session running: it starts Claude Code's Remote Control server at sign-in, so the session is reached from
claude.ai/code or the Claude app, and the colour of its mouth shows whether the session is there.

![Galena's moods](docs/moods.png)

| Piece | Role |
|---|---|
| `body/` | `galena.exe`: a native C++ program that draws Galena in a transparent, always-on-top window, plays recordings, takes commands on a named pipe, and keeps the Claude session |
| `python/galenaClient` | The pipe client (`body.py`), the voice (`voice.py`: ElevenLabs), the lines ElevenLabs keeps (`history.py`), questions to the owner (`question.py`), the bank of saved phrases (`phrases.py`), speaking (`speech.py`), installing a build (`deploy.py`), the plan usage the usage lights show (`usage.py`, asked of `claude.exe`), the Codex usage the cat shows (`codexUsage.py`), resets (`resets.py`), offers a service does not report (`offers.py`), and all the plans read at once (`plans.py`) |
| `python/galenaMcp` | The `galena` MCP server |

## Tools

| Tool | Does |
|---|---|
| `say(text, mood)` | makes a new line (at most 800 characters) with ElevenLabs and speaks it while the body acts the mood; returns at once with the line's length. The recording is not kept. A line said while another plays waits its turn |
| `sayPhrase(name)` | speaks a saved phrase in the mood it was saved with, without ElevenLabs |
| `greet()` | says the saved greeting for the time of day: `goodMorning` before noon, `goodAfternoon` until six, `goodEvening` after |
| `listPhrases()` | every saved phrase, with the words and mood it was made from |
| `savePhrase(name, text, mood)` | makes a short phrase or sound (at most 60 characters) and saves it under a name, replacing one already there |
| `forgetPhrase(name)` | removes a saved phrase and its recording |
| `listLines(count)` | the lines ElevenLabs made most recently, newest first, with each one's id, time and words |
| `writeLine(lineID, path)` | writes a line ElevenLabs made earlier to a new `.wav` or `.mp3` file (`.mp3` needs `ffmpeg`), as it was first heard and without spending credits |
| `setMood(mood)` | sets the mood the body rests in between lines |
| `gesture(name)` | plays one short movement |
| `stopSpeaking()` | cuts off the line being spoken and drops the lines waiting behind it |
| `ask(question, choices, fields, detail, secretPath, secretNotes, replaceSecret, waitSeconds)` | asks the owner at their desk, only for what must stay out of chat (a secret to type, something secured to show): a letter stands up out of a slot in Galena's head and the question opens when they click it. It takes typed, hidden or picked answers; the body writes secret answers to OpenBao itself, so they never cross the pipe or come back (see [Questions](#questions)) |
| `awaitAnswer(waitSeconds)` | waits again for the answer to the question that is up |
| `showSecret(title, secretPath, fields, detail, waitSeconds)` | shows the owner fields of an OpenBao entry (a login made for them, a key they need) through the letter in the slot: each hidden until they press the eye, with a copy button, and only **Close**; the body reads them from OpenBao itself (see [Questions](#questions)) |
| `withdrawQuestion()` | takes down the question that is up |
| `restartBody()` | starts the body, or replaces a running one with the build now on disk; it comes back where it was, and the Claude session carries on |
| `reloadGalena()` | restarts these tools on the code now on disk and reports which were added, removed or changed |

Moods: neutral, pleased, amused, dry, curious, worried, sorry, excited, sleepy. Gestures: nod, tilt, hop, tap, shake.

## The session Galena keeps

With a settings file that names a session, `galena.exe` keeps one Claude Code session alive. A shortcut to the
installed `galena.exe` in the Startup folder (`shell:startup`) is all it takes to have both at sign-in.

`%LOCALAPPDATA%\galena\settings.txt` holds one `key=value` per line. Without the file, or with only `volume`, `framesPerSecond` and the
`usage` keys in it, Galena is a body only; any other key makes it keep a session, and then `home` is required.

| Key | Is |
|---|---|
| `volume` | the loudness of Galena's voice, a whole number from 0 to 200; 100, the voice as recorded, when left out. The knob writes it |
| `framesPerSecond` | the most frames the body draws in a second, 1 to 1000; 60 when left out. Frames are presented on the monitor's refresh, so the refresh rate is the most it reaches |
| `usageAmberAt`, `usageRedAt` | where a usage light turns amber and red, for both lights: whole numbers, amber from 1 to 99 and red above it, at most 100; 75 and 90 when left out |
| `usageEbb` | `on` or `off`: whether an amber or red light breathes; `on` when left out |
| `usageReducedMotion` | `system`, `on` or `off`: `on` holds the lights still; `system`, the default, follows Windows' **Show animations in Windows** |
| `usageHoldSeconds` | how long each usage value sent to the body holds before it becomes unknown, 1 to 86400; 600 when left out |
| `home` | the folder the session runs in; required |
| `claude` | the `claude.exe` to run; found on the PATH when left out |
| `name` | the session's name in claude.ai/code; `Galena` when left out |
| `state`, `projects` | where Galena keeps its own files, and where Claude Code keeps its per-folder files; `%LOCALAPPDATA%\galena` and `%USERPROFILE%\.claude\projects` when left out |
| `maximumStarts`, `startWindowMinutes`, `maximumMismatches`, `stableRunSeconds`, `restartDelaySeconds`, `failedStartDelaySeconds`, `registrationWaitSeconds`, `loginCheckSeconds` | the limits and waits below; 5, 10, 3, 120, 10, 60, 90 and 15 when left out |

Galena runs `claude remote-control --name <name> --spawn same-dir --capacity 1` in `home`, hidden, with the environment
a fresh sign-in has. (The spawn mode is given so that the server does not stop to ask for it.) The light of its mouth follows the link to that session:

| Light | Means |
|---|---|
| green | the session is there |
| amber, pulsing | it is being started |
| grey | there is no session: none is kept, it has stopped, or Galena has given up |
| red, pulsing | Claude Code is signed out. Galena says so once; the session starts by itself once the sign-in is done |

![The light of Galena's mouth: green, amber, red with the power button, and grey](docs/session.png)

With no session Galena is dormant: eye shut, still, breathing slowly. It wakes when the light turns green, and for as
long as it is speaking.

- **No window opens by itself.** When the session needs the person at a terminal, a power button takes the eye's
  place and nothing happens until it is pressed. It goes away once the session is there.
  - *First start.* Galena tries hidden. If the server registers, that is all. If it ends or stays silent for
    `registrationWaitSeconds`, Claude Code probably has something to ask, such as whether to trust the folder: the
    button opens the server in a terminal, where the person answers. Once Galena is green that terminal can be closed,
    and the session comes back hidden.
  - *Signed out.* The button, or **Log in to Claude** on the right-click menu, opens the sign-in.
  - *Given up.* The button tries again.
- **`galena.exe --diagnostic`** shows every start in a terminal without being asked. A shown server that fails waits
  for a key before its terminal closes.
- **The terminal Galena opens is a classic console window**, hosted by `conhost.exe` directly. A new console left to
  Windows may be handed to Windows Terminal, and a tab opened that way passes typing to a plain question but not to a
  program reading raw keys, which is how Claude Code asks most things.
- **A server that exits is started again**, after `restartDelaySeconds`, or `failedStartDelaySeconds` when it ran for
  less than `stableRunSeconds`. More than `maximumStarts` starts in `startWindowMinutes` and Galena gives up, grey, and
  says so.
- **The session stays in one Remote Control environment.** Every claude.ai session belongs to the environment its
  server registered, so a server that registers a new one strands the old sessions. The server reuses the environment
  named in its pointer file (`bridge-pointer.json` under `projects`), and registers a new one when the pointer is
  missing, names a process ID that is alive again (possible once the pointer is over 4 hours old), or Anthropic
  answers that the environment is gone. Galena pins the first environment the server registers. Before each start it
  makes the pointer name the pinned environment and refreshes its write time; after each start it reads the pointer
  back, and stops a server that joined any other. `maximumMismatches` of those in a row and it gives up. To accept a
  new environment, delete `pinnedEnvironment.txt`.
- **Closing the body leaves the session running.** `restartBody` and the `quit` command close only the body, and the
  next body picks the running server up. A server that had not yet registered, left waiting on its first start, is
  stopped instead and started afresh. **Quit Galena** on the menu, and the `shutdown` command, stop the server too.
- **The lines Galena says by itself** (signed out, given up; it wakes to say them), and its lines about usage (voice
  credits low, out or back; Claude's week, Fable's week and Codex low, out or reset), are recordings in `lines` under `state`,
  made once ahead of need with `python -m galenaClient recordLines`, so speaking them needs neither Python nor
  ElevenLabs credits.
- **The log** is `logs\galena-<date>.log` under `state`, kept for 90 days. `logs\serverError.log` holds what the last
  hidden server wrote to its error output.

## Transcript archive

While Galena's tools run they keep a long-term archive of every Claude Code transcript on this machine, since Claude
Code deletes old transcripts and can rewrite a long one shorter. Each minute they look at every JSONL file under
`~\.claude\projects` and append its new lines to a gzip file of its own at the same path under
`%LOCALAPPDATA%\galena\transcripts`, as a new gzip member; `index.json` there records how far each was read. A transcript
that grew is read on from there; one that shrank or changed at its start is read whole, and only lines not already
archived, known by their `uuid` or else by their content, are added. A line still being written waits for its newline.
Nothing in the archive is ever removed, and a transcript deleted from Claude Code stays in it. `logs\archive.log`
under `%LOCALAPPDATA%\galena` records each pass that added lines. The archive files read as ordinary gzip.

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
right-click it for its menu. Clicks pass through the empty space around it, and it never takes the foreground. One body
answers on a pipe; a second one started on the same pipe says so and exits.

It draws each frame on the GPU (Direct2D into a swap chain that DirectComposition shows with its transparency) and
presents it on the monitor's refresh, at most `framesPerSecond` times a second. Under the picture the window is
layered with an all but invisible mask of what the last frame drew, read back from it, so Windows hit-tests it pixel
by pixel: the pointer is caught where Galena is drawn and passes through everywhere else. A hidden body draws nothing;
`--render` draws in software.

The pictures in this README are drawn from the body itself: with the body built, `docs\drawPictures.ps1` renders
every state with `--render`, opens a question window on a hidden body of its own, and lays them out in `docs`.

### Questions

A client asks the owner something with `ask`, only when it must be kept out of chat: secured input such as a
secret, or something secured to show them. Feedback, choices and settings are asked in chat. A letter comes sideways
out of a slot cut just inside the top of Galena's face, flap to the left and sealed in blue, clear of the bird's perch,
and nothing opens until it is clicked. The click opens the question's window
beside Galena: its heading and words, its fields, a button for each choice and **Not now**. It is drawn in the light or
dark theme Windows uses for apps, as it was when the window opened. It is the one window the
body opens that takes the keyboard, and it has the right to because the person's click asked for it. It is not owned by
the body, so when it closes the keyboard goes back to the window the person was in.

![A question waiting as a letter in the slot, and the window a click on it opens](docs/question.png)

- **Fields** are typed (`text`), typed hidden (`secret`) or picked from a list (`pick`). The choice buttons stay off
  until every required field has an answer. **Not now**, or closing the window, answers cancelled.
- **A secret never leaves the body except to OpenBao.** A question with a secret field offers one choice, and the
  tools tell the body where its answer goes: OpenBao's address, the AppRole login Windows Credential Manager keeps for
  it, and `secretPath`. On that choice the body itself logs in with that AppRole and writes every answered field by its
  name, plus `secretNotes` (an expiry date, a comment), to that path. The pipe carries only the choice, the fields that
  are not secret, which fields were secret and where they went, so nothing that reads the pipe, the tools or the
  session ever holds a secret. An entry already at that path is refused before the question goes up, and the write is
  check-and-set, so one that appears while the question is up is not overwritten either, unless `replaceSecret`. A
  secret OpenBao does not take is not kept: `ask` says why, and it has to be asked for again. The body clears what was
  typed when the window closes and what it sent once it is sent.
- **A secret shown to the person is read by the body.** `showSecret` names the OpenBao entry and the fields to show;
  the body reads them from OpenBao itself as the question goes up, and the letter appears once they are read (a read
  that fails comes back as the reason, with nothing shown). Each field is masked in a read-only box with an eye (crossed out once shown) and a copy icon beside it, each
  named in a tip under the pointer, and the window has only **Close**. Copy puts the value on the clipboard marked for
  Windows to keep out of clipboard history and cloud sync. Nothing of it crosses the pipe, and the body clears it when
  the window closes.
- **One question is up at a time.** `ask` waits up to `waitSeconds` (at most 1500); a question not answered by then
  stays up, `awaitAnswer` waits again and `withdrawQuestion` takes it down. A body that restarts drops its question.

### Volume knob

A small knob on the side of the head sets the loudness of Galena's voice alone, apart from the system's volume and
every other program's. Drag it up to turn it up and down to turn it down (one step a pixel), or turn the mouse wheel
over it (five steps a notch; Windows passes the wheel to a window it does not focus only while **Scroll inactive
windows when hovering over them** is on). Its pointer is straight up at 100 and turns 135 degrees either way to 0 and
200; while the pointer is over the knob, while it turns and for a moment after, the number shows beside it.

![The volume knob at 0, 100 and 200, and while it turns](docs/knob.png)

The volume is kept as `volume` in the settings file, written when a turn ends. 100 plays the recording unchanged; the
gain is the square of the share of 100 (50 is a quarter of the amplitude, 12 dB down; 0 is silence; 200 is four
times, 12 dB up). Recordings already peak close to full scale, so above 100 a limiter holds every sample under it: the
gain dips over the 2 ms before a peak to what the peak allows and comes back over 80 ms, so a boosted line is louder
and more even rather than clipped. A turn while a line is playing is heard within a fifth of a second.

### Usage lights

Two small LEDs on the side panel, above the knob, show how much of the Claude plan's weekly limits is spent: **Week**
(all models) on top, **Fable** (the Fable model's own weekly limit) below it. A light is either lit, its dot and glow
together, or not shown at all. Below `usageAmberAt` (75%) it shows blue, and only while pointed at or pinned; from there
it lights amber on its own, and from `usageRedAt` (90%) red. While either is amber or red both are lit, each in its own
colour, so their places tell them apart. An amber or red light breathes on its own value, gently and a
little deeper and faster as its week fills, though never below half its brightness and never changing its colour. The
lights hold still at their mean brightness under reduced motion, with `usageEbb=off`, and while Galena is dormant. A
value that is not known is never taken as zero: its light shows nothing at rest.

Pointing at the side panel above the knob lights both and shows `Week n%` and `Fable n%` beside them (`n/a`, with a
hollow ring for the light, when a value is not known); the words show only while the pointer is there, in every state,
and they and any light shown only for the pointer fade 300 ms after it leaves. A click there pins the lights: they stay
showing and lit, a faint ring around each
marks them pinned, and their words take a darker edge while pointed at. A second click unpins them. A press that moves
past Windows' drag threshold moves the body as anywhere else, and is not a click.

![The usage lights: dark at rest, pointed at, amber, amber and red, pinned, and not known](docs/usage.png)

The body does not find the usage itself; a client sends each value with the `usage` command, and a value not sent
again within `usageHoldSeconds` becomes unknown, so a client that has stopped leaves no stale number. The usage is not
kept in the settings file.

**Where it comes from.** While Galena's tools run they ask `claude.exe` for it: every 5 minutes, give or take 30
seconds, they start `claude.exe -p --input-format stream-json --output-format stream-json --verbose
--no-session-persistence --safe-mode --strict-mcp-config --tools ""` in an empty folder of Galena's,
`%LOCALAPPDATA%\galena\usage`, hidden, with the environment of a fresh sign-in, and send it two control requests,
`initialize` and `get_usage`. `claude.exe` answers with its own sign-in, so Galena never handles a token; no model is
asked anything, no session is kept, and safe mode and the empty MCP configuration keep the owner's hooks, skills,
plugins and MCP servers from starting. The process, and anything it started, is ended once it has answered or after 60
seconds. Week is the answer's `rate_limits.seven_day.utilization_precise`; Fable is the `rate_limits.limits` entry of
kind `weekly_scoped` whose `scope.model.display_name` is `Fable`. Each is shown as a whole percent, rounded half up, and
as unknown once its `resets_at` has passed. The values are sent to the body at once and again every minute, and every
watcher sends its values again as soon as `restartBody` has started a body.

`get_usage` is not a published interface. An answer of any other shape, a refusal, a process that ends or does not
answer in time, `rate_limits_available` false, a missing week or a missing Fable entry each make the values unknown,
never a guess; the reason goes to `logs\usage.log` under `%LOCALAPPDATA%\galena` (kept 90 days), and failed asks back
off, doubling up to 30 minutes. `python -m galenaClient readUsage` asks once and prints what the lights would show.

**Codex.** The tools also read the Codex plan's usage every 5 minutes, give or take 30 seconds: they start `codex.exe
app-server` hidden in `%LOCALAPPDATA%\galena\usage\codex` with the environment of a fresh sign-in and send it
`initialize`, `initialized` and `account/rateLimits/read` over its JSON-RPC. Codex answers with its own sign-in; no
model is asked anything. The session is the window 300 minutes long and the week the one 10080 minutes long, whichever
slot each is in; a window with no reset time has not begun. The request is marked experimental, so an answer of any
other shape is an error, logged to `logs\usage.log`, and failed reads back off as above. The values go to the body's
cat (see **Pets**) at once and again every minute. `python -m galenaClient readCodexUsage` reads it once and prints it.

**Resets.** The tools also notice a window starting over: Claude's week, Fable's week, Codex's session and week, and
ElevenLabs' monthly credits, read every 5 minutes from `/v1/user/subscription`. A window has started over when its next
reset time moves more than an hour later; a falling percent alone is not a reset. The reset is dated to when the old window was due to end, or to
when it was noticed if it ended early, logged to `logs\usage.log`, and kept with each window's next reset time in
`%LOCALAPPDATA%\galena\usage\resets.json`, so a reset while Galena was not running is noticed on its next read. A new
Codex session and a new month of credits are told to the pets with `pet reset`; the other resets show nothing yet.

**Free resets and boosts.** A service may give a free reset, which empties its usage before the window is due and must be
used by a deadline, or for a while let usage go further (twice as far, say). `readPlans`, a tool and
`python -m galenaClient readPlans`, reads all three plans at once: the percent used and next refill of each window, the
free resets held and any boost. A service that cannot be read has its reason under `error` and hides no other. Codex
reports its free resets in the answer above (`rateLimitResetCredits`). `claude.exe` reports neither, though claude.ai
shows both under Settings > Usage, so Claude's are noted by hand with the `noteOffer` tool and kept in
`%LOCALAPPDATA%\galena\usage\offers.json`; with none noted, there may still be one. A noted offer is dropped once it
ends. A free Claude reset is also dropped once used: the week falls by more than 5 points to 5% or less with its reset
time unchanged. `forgetOffer` drops one by hand. The body shows them as presents and a sign (see **Presents and boosts**).

### Pets

Two pets show the other plans Galena runs on. Each shows only while a client has sent it a value, and like the usage
lights takes its values with a command (`pet`), holds each for `usageHoldSeconds`, and keeps none in the settings. Their
amber and red start at `usageAmberAt` and `usageRedAt`.

**The cat** sits by Galena's front right foot and shows Codex. Its antenna droops with the session used: straight up
when the session is fresh, bent over at half, hanging to the floor when it is spent, and then the cat is asleep. The
antenna's tip is a light for the week, blue, amber or red, breathing as the usage lights do; a hollow tip when the week
is not known. Its mouth is a dark lip over a line of light, wrapped into the left edge as Galena's is. Pointing at the
cat shows `Session n% · Week n%`. When a new session starts the cat gets the zoomies: it runs under Galena and back.

![The cat: a fresh session, half the session, asleep when it is spent, and pointed at](docs/cat.png)

![The cat's zoomies under Galena](docs/zoomies.png)

**The bird** is a cassette with tape-loop wings and a pencil beak, perched on Galena's head; it shows ElevenLabs'
credits. Its reels hold the month's credits as tape, unused on the left and used on the right. While Galena speaks it
hovers and its reels turn; running low it wobbles; out of credits it has landed with its tape gone slack. A new month
rewinds the tape. Pointing at it shows `Voice n%`.

![The bird: a full month, half used, running low, out, while Galena speaks, rewinding, and pointed at](docs/bird.png)

While Galena is dormant both are still: the cat sleeps and the bird stays perched.

The tools send them their values: the cat's from the Codex read above, the bird's from `/v1/user/subscription`, as the
whole percent of the month's credits used, 100 only once none are left. The canvas has room above the head so the bird
can hover while Galena hops.

### Presents and boosts

**A free reset is a wrapped present**, one for each reset held, sized for whoever gets it: a big box on the floor under
Galena for Claude, a small flat one beside the cat for Codex, and a slim one on Galena's head beside the bird for
ElevenLabs. Several stand in a stack, the one to use first on top (three are drawn at most; the words give the count).
On its last day a present's ribbon turns from blue to amber and the top one's lid sits askew. Pointing at a present
shows whose it is and how long is left, `Claude reset · 3 days left`, or on the last day `use by` and the time. A new
present drops in; one gone before its end was used, and opens: the lid goes up, a blue light rises out and it fades. One
forgotten by hand opens the same way. One that ends is simply gone.

**Clicking a present uses the reset, or goes to where it can be used.** Claude's opens claude.ai's Settings > Usage page,
the only place its reset can be used. Codex's opens a window that asks first, since a reset cannot be undone; once
confirmed, the tools ask Codex to use it (`account/rateLimitResetCredit/consume`, in `codexUsage.py`) and the present
says how it went. The body only hands the confirmation over, with `wanted`, and drops one that no tools take up within 30
seconds. Each attempt has a key kept in `%LOCALAPPDATA%\galena\usage\codex\resetAttempt.txt` until Codex settles it, so
an attempt whose answer was lost is tried again without using a second reset. `useCodexReset` is the same as a tool, for
when the owner asks the session to use it. ElevenLabs' present does not open.

**While Claude's usage goes further**, Galena's face carries a sign of it: a string of Christmas lights along its top
edge in December and January, and a green circle with the factor (`2×`) in the corner for the rest of the year. Pointing
at it shows the factor and when it ends. `seasons` in `offers.cpp` holds which months wear which sign, so another season
is one line there and its drawing. A boost noted for another service is given by `readPlans` but not shown.

![Presents and Christmas lights, pointed at, a last day with a stack, one being opened, and the circle](docs/presents.png)

Dormant or under reduced motion the lights hold still and presents come and go without their movements. The values come
with the `offer` command and are held for `usageHoldSeconds`; the tools send what Codex reports and what is noted with
`noteOffer`, at once and again every minute.

### Options

| Option | Does |
|---|---|
| `--scale <0.2-3>` | size; 0.6 by default, times the display's scaling |
| `--pipe <name>` | the pipe to answer on; `galena` by default |
| `--place <file>` | where the body keeps its place on the desktop; `%LOCALAPPDATA%\galena\place.txt` by default. A place off every screen gives way to the bottom right |
| `--settings <file>` | the session's settings; `%LOCALAPPDATA%\galena\settings.txt` by default. With `--render`, the usage keys it holds shape the picture |
| `--diagnostic` | shows the session's server in a terminal on every start |
| `--silent` | plays silence of each line's length, so the body acts without sound |
| `--hidden` | shows no window |
| `--render <file.png> [--mood <mood>] [--link <link>] [--level <0-1>] [--seconds <n>] [--asleep] [--button] [--question] [--volume <0-200>] [--turning] [--usageWeek <0-100 or unknown>] [--usageFable <0-100 or unknown>] [--hover] [--pinned]` | writes one still picture and exits; `--level` opens the mouth as speech of that loudness would, `--asleep` draws it dormant, `--button` draws the power button, `--question` the letter of a waiting question, `--volume` turns the knob, `--turning` shows it being turned, `--usageWeek` and `--usageFable` set the usage lights (unknown by default), `--hover` shows them as under the pointer, with their words, `--pinned` as pinned; `--seconds` is also where the lights are in their breath. `--petSession`, `--petWeek` and `--petVoice` (0-100 or unknown) set the pets, `--petHover` shows their words, `--zoomies <0-4>` and `--rewind <0-2.5>` are seconds into the cat's run and the bird's rewind. `--claudeResets`, `--codexResets`, `--voiceResets` and `--claudeBoost` take what the `offer` command does, `--now <seconds since 1970>` is the time they are drawn at (the present by default), `--offerHover` shows their words, and `--arriving <0-1>` and `--opening <0-1.8>` are seconds into a present's coming and its opening |
| `--mix <recording.wav> --into <file.wav> [--volume <0-200>]` | writes the recording as Galena would play it at that volume (100 by default) and exits |

A run that shows no window (`--hidden`, `--render`, `--mix`) reports a failure on its error output alone; any other
shows it in a message box as well.

Lines play on the default audio output. When that changes in the middle of a line, or the device goes away, the line
moves to the new default and carries on from where it was.

### Commands

The body takes one command per line (UTF-8) on `\\.\pipe\galena` and answers each with one line, `ok` (and a value) or
`error <reason>`. Only the account the body runs as may open the pipe, and only from this machine.

| Command | Answer | Does |
|---|---|---|
| `vocabulary` | `ok moods=<names> gestures=<names>` | every mood and gesture the body knows, comma separated |
| `status` | `ok mood=<resting mood> speaking=<0 or 1> queued=<lines waiting>` | |
| `link` | `ok <ready, starting, down or login>` | the link to the session, as the light shows it |
| `button` | `ok <shown or hidden>` | whether the power button is waiting to be pressed |
| `press` | `ok` | presses the power button, as a click on it does |
| `ask title=<words> [detail=<words>] [field=<kind>,<name>,<label>,<initial>,<0 or 1>[,<option>...]]... choice=<words>... [store=<address> login=<credential> path=<path> [note=<name>,<words>]... [replace=1]]` | `ok` | puts a question in the slot on Galena's head; every value is percent-encoded (UTF-8), a field's kind is `text`, `secret`, `pick` or `reveal` and 1 marks it required, a pick takes its options, a secret and a reveal start empty; at most 8 fields and 1 to 6 choices. A question of `reveal` fields alone has no choices, only Close, and names the store, login and path its fields are read from, each field by the entry's own field name. A question with a secret field takes one choice and names where its answer is saved: OpenBao's `https://` address (or `http://127.0.0.1`, which never leaves the machine), the Credential Manager entry holding the AppRole login, the entry's path, notes saved beside it, and `replace=1` to write over an entry already there |
| `question` | `ok <none, reading, waiting, open, saving, cancelled, closed, answered choice=<words> field=<name>,<kind>,<value>... [secret=<name>... saved=<path>], or failed reason=<words>>` | where the question is; an answer, cancelled, closed (a reveal), or a secret OpenBao did not take or give, is handed over once and then the question is gone. No secret's value is ever in it |
| `open` | `ok` | opens the waiting question, as a click on it does |
| `withdraw` | `ok` | takes the question down, closing its window, and drops an answer not yet taken; refused while a secret is being saved |
| `mood <name>` | `ok` | sets the resting mood |
| `gesture <name>` | `ok` | plays a movement |
| `say <mood> <path>` | `ok <milliseconds>` | plays a WAV file (16-bit mono PCM, 8 to 48 kHz) acting the mood, after any line already playing |
| `stop` | `ok` | cuts off the line and drops the queue |
| `volume` | `ok <0-200>` | the voice's volume, as the knob shows it |
| `volume <0-200>` | `ok` | turns the knob to that volume and keeps it in the settings file |
| `usage` | `ok week=<0-100 or unknown> fable=<0-100 or unknown>` | the plan's weekly usage, as the usage lights show it |
| `usage <week or fable> <0-100 or unknown>` | `ok` | sets one usage light, for `usageHoldSeconds`; it is not kept |
| `pet` | `ok codexSession=<0-100 or unknown> codexWeek=<...> voice=<...>` | the percents used the pets show |
| `pet <codexSession, codexWeek or voice> <0-100 or unknown>` | `ok` | sets one pet value, for `usageHoldSeconds`; it is not kept |
| `pet reset <codexSession or voice>` | `ok` | a window started over: the cat runs, or the bird rewinds from the value it showed (from full when it showed none); nothing while Galena is dormant |
| `offer` | `ok claudeResets=<times, none or unknown> codexResets=<...> voiceResets=<...> claudeBoost=<factor>@<time>, none or unknown` | the free resets held and the boost, as shown |
| `offer <claudeResets, codexResets or voiceResets> <times, none or unknown>` | `ok` | sets when each free reset held must be used by, comma separated, in whole seconds since 1970 or `never`, for `usageHoldSeconds`; it is not kept |
| `offer claudeBoost <<factor>@<time>, none or unknown>` | `ok` | sets how many times as far Claude's usage goes and until when, as `2@1767484800`, for `usageHoldSeconds`; it is not kept |
| `unwrap <claudeResets or codexResets>` | `ok` | opens a present, as a click on it does: Claude's usage page (a hidden body opens none), or the window that asks whether to use the Codex reset |
| `wanted` | `ok <none or codexResets>` | the reset the person has confirmed, handed over once |
| `resetDone <words>` | `ok` | ends the use of the reset handed over; its present shows the words, percent-encoded, for 15 seconds |
| `where` | `ok <left> <top>` | the body's place on the desktop, in pixels |
| `move <left> <top>` | `ok` | moves the body and keeps the place |
| `quit` | `ok` | closes the body and leaves the session running |
| `shutdown` | `ok` | stops the session's server and closes the body |

## Voice

Galena's voice is an ElevenLabs designed voice (`voice.py` holds its ID and the model). The API key is the OpenBao
secret `services/elevenlabs/api`, field `apiKey`. A mood adds a delivery tag to the text sent, such as `[deadpan]` for
dry.

Speaking is a choice between two ways, made each time:

- **A new line** (`say`) is made by ElevenLabs, said once and not kept: the recording is removed as soon as the body
  holds the sound. Explanations and anything particular to the moment go this way.
- **A saved phrase** (`sayPhrase`) plays from the phrase bank at no cost: short acknowledgments, greetings and
  reactions that are wanted again and again, and that a new line can follow.

The phrase bank is `%LOCALAPPDATA%\galena\phrases`: one WAV file per phrase, and `phrases.json` holding each phrase's
name with the words and mood it was made from. Only `savePhrase` adds to it, and a phrase is at most 60 characters, so
the bank stays a set of short building blocks. Saving under a used name makes the phrase again, which is how a poor
take is replaced.

## Setup

With Python 3.14, from this folder (`facetClient`, which reads OpenBao, comes from the `mcps` repository):

```powershell
python -m venv .venv
.venv\Scripts\python.exe -m pip install -e <mcps checkout>\facet
.venv\Scripts\python.exe -m pip install -e .
```

Tests (the network, OpenBao and Claude Code stood in for; the real body, hidden and silent, on pipes of its own). The
stand-in OpenBao listens on this machine's loopback, and its AppRole login is a Credential Manager entry that lasts
until sign-out and is deleted after each test:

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
