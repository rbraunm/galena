# galena

A desktop character that gives a Claude session a face and a voice. The global `~/.claude/CLAUDE.md` standards apply;
these are the rules particular to this repo.

## Body
- `body/` is Windows only: C++20, MSVC, warnings are errors. It uses the Windows SDK alone (Direct2D, WIC, waveOut); no third-party libraries.
- C++ follows the same style as everything else: 2-space indentation, types in PascalCase, everything else drinkingCamelCaseWithABBR. Names the Windows API imposes stay as it requires.
- The body is the authority on moods and gestures (`pose.cpp`). Nothing else keeps a list to check against; a client asks the body (`vocabulary`). The tool descriptions name them for the model, and a test holds those to the body's answer.
- A command the body does not know, or an argument outside its vocabulary, is answered with `error`. It never guesses.
- The body never takes the foreground or the keyboard. Only a window the person opens with a click on Galena (a terminal, a question) does.
- The body keeps the Claude session (`session.cpp`) and is the only thing that starts it. The session gets the environment of a fresh sign-in, never the body's own, which may have come from another Claude Code session.
- Galena does not answer Claude Code's questions for the person. A folder's trust is theirs to give, in a terminal they opened.
- No window opens by itself. Whatever needs the person at a terminal waits behind the power button until they press it; only `--diagnostic` shows a terminal unasked. A question waits as a letter in the slot on Galena's head until they click it.
- A terminal Galena opens is hosted by `conhost.exe` directly, never left to Windows' default terminal: a Windows Terminal tab opened by handoff does not pass typing to a program reading raw keys.
- With no session Galena is dormant: nothing about it moves or looks around as if someone were there.
- The light is the session keeper's word alone; no command sets it.
- The body runs from its installed copy, never from `body\build`: a body running from there locks the file the next build writes. After a build, `restartBody` installs it.

## Python
- `python/` holds `galenaClient`, `galenaMcp` and `tests`; `pyproject.toml` pins the dependencies; the project has its own `.venv`.
- stdout is the MCP protocol channel; nothing else prints to it.
- Expected tool failures raise `ToolError` with the reason.
- `galenaMcp/front.py` keeps Claude Code's connection and stays small, so it rarely changes; tools live in the worker (`server.py`) and reach a running session through `reloadGalena`. A change to the front itself needs the server reconnected.
- Secrets come from OpenBao, never from tool arguments, environment variables, or the repo.
- A secret typed into a question goes to OpenBao and never comes back to the session. The body writes it there itself;
  it never crosses the pipe. A secret shown to the person is read from OpenBao by the body the same way.

## Voice
- Every new line costs ElevenLabs credits, and its text leaves this machine. Tests never reach ElevenLabs; the network is stood in for.
- A check that can fail before a line is recorded runs before it.
- Nothing is kept by accident. A new line is said once and its recording removed; only `savePhrase` adds to the phrase bank, and only short phrases. There is no cache keyed on what was said.
- Which phrases a machine has saved is its own tuning. The repo ships none.
- How a machine says a name is its own tuning too. `%LOCALAPPDATA%\galena\voice.json` names the ElevenLabs
  pronunciation dictionaries every line is spoken with, at most three. The repo ships none and a clone speaks
  without any; a dictionary id is not a secret and does not belong in OpenBao.

## Tests
- Tests start the real `galena.exe` with `--hidden --silent`, each on a pipe of its own and with its own `--settings`, so they show nothing, play nothing, and leave a running Galena and its session alone. `runningBody.testOptions` gives those options.
- Claude Code is stood in for by `tests/standInClaude.py`. No test starts the real `claude`, and none opens a terminal: what the power button opens is checked by hand.
- Build the body before running them.

## Local tuning
- `CLAUDE.local.md`, `.claude/settings.local.json` and `local/` are ignored by git. They hold one machine's own tuning for the session that speaks as Galena: its persona, when it speaks, and the context it needs. A clone starts without them; nothing in the repo may depend on them.
- Galena's tools are registered for this folder alone, so one session, started here, holds the voice. Other sessions message that session; they do not get the tools.
