"""Galena's tools as a worker process of the front (galenaMcp), which starts it with python -m galenaMcp.worker. While it
runs it also keeps the body's usage lights on the Claude plan's usage and its pets on the Codex plan's usage and
ElevenLabs' credits, and notices the Claude plan's weeks, Codex's session and week, and ElevenLabs' month starting over."""
import threading

from galenaClient import codexUsage, resets, usage
from galenaMcp.server import server

usage.keepLog(usage.logPath())
watch = resets.ResetWatch(resets.resetsPath())
threading.Thread(target=usage.watchUsage, kwargs={"resets": watch}, daemon=True).start()
threading.Thread(target=usage.watchVoiceCredits, args=(watch,), daemon=True).start()
threading.Thread(target=codexUsage.watchCodexUsage, args=(watch,), daemon=True).start()
server.run()
