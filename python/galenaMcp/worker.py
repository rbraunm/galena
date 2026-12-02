"""Galena's tools as a worker process of the front (galenaMcp), which starts it with python -m galenaMcp.worker. While it
runs it also keeps the body's usage lights on the Claude plan's usage."""
import threading

from galenaClient import usage
from galenaMcp.server import server

usage.keepLog(usage.logPath())
threading.Thread(target=usage.watchUsage, daemon=True).start()
server.run()