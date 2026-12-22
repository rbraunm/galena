"""Galena's tools as a worker process of the front (galenaMcp), which starts it with python -m galenaMcp.worker. While it
runs it also keeps the body's usage lights on the Claude plan's usage and its pets on the Codex plan's usage and
ElevenLabs' credits, notices the Claude plan's weeks, Codex's session and week, and ElevenLabs' month starting over, uses
a Codex reset the owner confirms at the body's present, and keeps the long-term archive of this machine's Claude Code
transcripts."""
import logging
import threading

from galenaClient import archive, codexUsage, offers, resets, usage
from galenaMcp.server import server


def logStoppedThread(stopped):
  logging.getLogger("galena.archive" if stopped.thread.name == "transcript archive" else "galena.usage").error(f"the {stopped.thread.name} watcher stopped",
    exc_info=(stopped.exc_type, stopped.exc_value, stopped.exc_traceback))


usage.keepLog(usage.logPath())
usage.keepLog(archive.logPath(), archive.log)
threading.excepthook = logStoppedThread
watch = resets.ResetWatch(resets.resetsPath())
offerBook = offers.OfferBook(offers.offersPath())
threading.Thread(target=usage.watchUsage, kwargs={"resets": watch, "offerBook": offerBook}, name="usage", daemon=True).start()
threading.Thread(target=usage.watchVoiceCredits, args=(watch,), name="voice credits", daemon=True).start()
threading.Thread(target=codexUsage.watchCodexUsage, args=(watch,), name="Codex usage", daemon=True).start()
threading.Thread(target=codexUsage.watchWantedReset, name="Codex reset", daemon=True).start()
threading.Thread(target=archive.watchTranscripts, name="transcript archive", daemon=True).start()
server.run()
