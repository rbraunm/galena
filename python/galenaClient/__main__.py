"""Sets Galena up from a script, with no Claude session:

  python -m galenaClient recordLines    records the lines the body says by itself into its lines folder
"""
import sys

from facetClient.secretStore import SecretStoreError
from galenaClient import lines
from galenaClient.voice import Voice, VoiceError, speechFolder

if __name__ == "__main__":
  if sys.argv[1:] != ["recordLines"]:
    raise SystemExit(__doc__)
  try:
    made = lines.recordLines(Voice(speechFolder()), lines.linesFolder())
  except (VoiceError, SecretStoreError, OSError) as error:
    raise SystemExit(f"galena: {error}")
  print(f"{len(lines.recordedLines)} lines are in {lines.linesFolder()}; ElevenLabs made {len(made)} of them")
