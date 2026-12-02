"""Sets Galena up from a script, with no Claude session:

  python -m galenaClient recordLines   records the lines the body says by itself that its lines folder lacks
  python -m galenaClient readUsage     asks claude.exe for the plan's weekly usage and prints what the lights would show
"""
import datetime
import sys

from facetClient.secretStore import SecretStoreError
from galenaClient import lines, usage
from galenaClient.voice import Voice, VoiceError

if __name__ == "__main__":
  command = sys.argv[1:]
  if command == ["recordLines"]:
    try:
      made = lines.recordLines(Voice(), lines.linesFolder())
    except (VoiceError, SecretStoreError, OSError) as error:
      raise SystemExit(f"galena: {error}")
    print(f"{len(lines.recordedLines)} lines are in {lines.linesFolder()}; ElevenLabs made {len(made)} of them now")
  elif command == ["readUsage"]:
    try:
      values = usage.shownValues(usage.readUsage(), datetime.datetime.now(datetime.timezone.utc))
    except (usage.UsageError, OSError) as error:
      raise SystemExit(f"galena: {error}")
    print(", ".join(f"{name} {'unknown' if value is None else f'{value}%'}" for name, value in values.items()))
  else:
    raise SystemExit(__doc__)