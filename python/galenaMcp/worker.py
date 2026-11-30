"""Galena's tools as a worker process of the front (galenaMcp), which starts it with python -m galenaMcp.worker."""
from galenaMcp.server import server

server.run()
