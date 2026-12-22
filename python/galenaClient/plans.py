"""Every plan Galena runs on in one answer: what is used, when it refills, the free resets held and any boost."""
import concurrent.futures
import datetime

from facetClient.secretStore import SecretStoreError
from galenaClient import codexUsage, offers, usage, voice

unread = (usage.UsageError, voice.VoiceError, SecretStoreError, OSError)


def told(moment):
  return moment.astimezone().isoformat(timespec="minutes") if moment is not None else None


def window(percent, resetsAt):
  return {"percent": percent, "resetsAt": told(resetsAt)}


def claudePlan(read, now):
  plan = read()
  shown = usage.shownValues(plan, now)
  limits = {"week": plan.week, **{name: plan.models.get(model) for model, name in usage.scopedLights.items()}}
  return {name: window(shown[name], limit.resetsAt) if limit else None for name, limit in limits.items()}


def codexPlan(read, now):
  plan = read()
  shown = codexUsage.shownValues(plan, now)
  return {"session": window(shown["session"], plan.session.resetsAt) if plan.session else None,
    "week": window(shown["week"], plan.week.resetsAt) if plan.week else None,
    "freeResets": [{"until": told(until)} for until in plan.freeResets if until is None or until > now]}


def voicePlan(read, now):
  credits = read()
  return {"month": {**window(usage.shownCredits(credits), credits.resetsAt), "creditsLeft": max(0, credits.limit - credits.used)}}


def readPlans(book, now=None, readClaude=usage.readUsage, readCodex=codexUsage.readCodexUsage, readVoice=voice.readCredits):
  """Asks every service at once. One that could not be read has only an error; what is noted for it is still given."""
  now = now or datetime.datetime.now(datetime.timezone.utc)
  noted = book.current(now)
  asks = {"claude": (claudePlan, readClaude), "codex": (codexPlan, readCodex), "voice": (voicePlan, readVoice)}
  plans = {}
  with concurrent.futures.ThreadPoolExecutor(len(asks)) as pool:
    answers = {service: pool.submit(plan, read, now) for service, (plan, read) in asks.items()}
    for service, answer in answers.items():
      try:
        plans[service] = answer.result()
      except unread as error:
        plans[service] = {"error": str(error)}
  for service, plan in plans.items():
    if service != "codex":
      plan["freeResets"] = [{"until": told(offer.until), "offerID": offer.offerID} for offer in noted
        if offer.service == service and offer.kind == "reset"]
    plan["boosts"] = [{"factor": offer.factor, "until": told(offer.until), "offerID": offer.offerID} for offer in noted
      if offer.service == service and offer.kind == "boost"]
  return plans
