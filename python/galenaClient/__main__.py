"""Sets Galena up from a script, with no Claude session:

  python -m galenaClient recordLines   records the lines the body says by itself that its lines folder lacks
  python -m galenaClient readUsage     asks claude.exe for the plan's weekly usage and prints what the lights would show
  python -m galenaClient readCodexUsage  asks codex.exe for the Codex plan's session and weekly usage and prints it
  python -m galenaClient readPlans     asks every service and prints its usage, refills, free resets and boosts
"""
import datetime
import json
import sys

from facetClient.secretStore import SecretStoreError
from galenaClient import codexUsage, lines, offers, plans, usage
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
  elif command == ["readCodexUsage"]:
    try:
      values = codexUsage.shownValues(codexUsage.readCodexUsage(), datetime.datetime.now(datetime.timezone.utc))
    except (usage.UsageError, OSError) as error:
      raise SystemExit(f"galena: {error}")
    print(", ".join(f"{name} {'unknown' if value is None else f'{value}%'}" for name, value in values.items()))
  elif command == ["readPlans"]:
    try:
      print(json.dumps(plans.readPlans(offers.OfferBook(offers.offersPath())), indent=2))
    except offers.OfferError as error:
      raise SystemExit(f"galena: {error}")
  else:
    raise SystemExit(__doc__)