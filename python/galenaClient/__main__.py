"""Sets Galena up from a script, with no Claude session:

  python -m galenaClient recordLines            records the lines the body says by itself that its lines folder lacks
  python -m galenaClient pushUsage [snapshot]   shows the status line's usage snapshot on the body once
"""
import sys

from facetClient.secretStore import SecretStoreError
from galenaClient import body, lines, usage
from galenaClient.voice import Voice, VoiceError

if __name__ == "__main__":
  command, arguments = sys.argv[1] if len(sys.argv) > 1 else None, sys.argv[2:]
  if command == "recordLines" and not arguments:
    try:
      made = lines.recordLines(Voice(), lines.linesFolder())
    except (VoiceError, SecretStoreError, OSError) as error:
      raise SystemExit(f"galena: {error}")
    print(f"{len(lines.recordedLines)} lines are in {lines.linesFolder()}; ElevenLabs made {len(made)} of them now")
  elif command == "pushUsage" and len(arguments) <= 1:
    try:
      percent = usage.pushUsage(arguments[0] if arguments else usage.snapshotPath())
    except (usage.UsageError, body.BodyError, OSError) as error:
      raise SystemExit(f"galena: {error}")
    print(f"the body shows the week at {'unknown' if percent is None else f'{percent}%'}")
  else:
    raise SystemExit(__doc__)
