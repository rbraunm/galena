"""Galena's tools as a worker process of the front (galenaMcp), which starts it with python -m galenaMcp.worker. While it
runs it also keeps the body's usage light on the status line's snapshot."""
import threading

from galenaClient import usage
from galenaMcp.server import server

threading.Thread(target=usage.watchUsage, args=(usage.snapshotPath(),), daemon=True).start()
server.run()
