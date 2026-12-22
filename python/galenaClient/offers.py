"""Offers on the plans Galena runs on: a free reset held until it is used, and a time when usage goes further. Codex
reports its own free resets. Claude's show only on claude.ai's Settings > Usage page: claude.exe does not report them,
so they are noted here by the session, from what the owner shows it or Anthropic publishes. Nothing noted is guessed."""
import dataclasses
import datetime
import json
import logging
import os
import threading

log = logging.getLogger("galena.usage.offers")
fileName = "offers.json"
services = ("claude", "codex", "voice")
kinds = ("reset", "boost")
sameWindowSeconds = 3600.0
# A used reset empties the week; what was used since the last reading may already be on it.
emptiedPercent = 5.0


class OfferError(Exception):
  pass


@dataclasses.dataclass(frozen=True)
class Offer:
  service: str
  kind: str
  until: datetime.datetime
  factor: float | None = None

  def __post_init__(self):
    if self.service not in services:
      raise OfferError(f"no service {self.service!r}; there are {', '.join(services)}")
    if self.kind not in kinds:
      raise OfferError(f"no kind of offer {self.kind!r}; there are {', '.join(kinds)}")
    if self.service == "codex" and self.kind == "reset":
      raise OfferError("Codex reports its own free resets; they are not noted")
    if not isinstance(self.until, datetime.datetime) or self.until.tzinfo is None:
      raise OfferError(f"until must be a time with a time zone, not {self.until!r}")
    if self.kind == "boost" and (isinstance(self.factor, bool) or not isinstance(self.factor, (int, float)) or not self.factor > 1):
      raise OfferError(f"a boost needs a factor above 1, not {self.factor!r}")
    if self.kind == "reset" and self.factor is not None:
      raise OfferError("a reset takes no factor")

  @property
  def offerID(self):
    return f"{self.service}-{self.kind}-{self.until.astimezone(datetime.timezone.utc):%Y%m%dT%H%MZ}"


def resetsValue(ends):
  """The body's value for the free resets held, given when each ends (None for one that does not), or None for unknown."""
  if ends is None:
    return "unknown"
  return ",".join("never" if end is None else str(int(end.timestamp())) for end in ends) or "none"


def bodyValues(noted):
  """The body's values for the offers noted. It shows one boost, Claude's largest."""
  resetsOf = lambda service: resetsValue([offer.until for offer in noted if offer.service == service and offer.kind == "reset"])
  boosts = [offer for offer in noted if offer.service == "claude" and offer.kind == "boost"]
  largest = max(boosts, key=lambda offer: (offer.factor, offer.until), default=None)
  return {"claudeResets": resetsOf("claude"), "voiceResets": resetsOf("voice"),
    "claudeBoost": f"{largest.factor:g}@{int(largest.until.timestamp())}" if largest else "none"}


unknownValues = {"claudeResets": "unknown", "voiceResets": "unknown", "claudeBoost": "unknown"}


def offersPath():
  return os.path.join(os.environ["LOCALAPPDATA"], "galena", "usage", fileName)


def parseMoment(text):
  try:
    return datetime.datetime.fromisoformat(text)
  except (TypeError, ValueError) as error:
    raise OfferError(f"{text!r} is not an ISO 8601 time") from error


class OfferBook:
  """The offers noted, kept in a file that is read each time, so a tool and a watcher see one another's changes."""
  lock = threading.Lock()

  def __init__(self, path):
    self.path = path
    self.lastWeek = None

  def load(self):
    try:
      with open(self.path, encoding="utf-8") as stored:
        raw = json.load(stored)
    except FileNotFoundError:
      return []
    except ValueError as error:
      raise OfferError(f"{self.path} is not readable JSON: {error}") from error
    if not isinstance(raw, list):
      raise OfferError(f"{self.path} holds a {type(raw).__name__}, not a list")
    noted = []
    for entry in raw:
      if not isinstance(entry, dict) or set(entry) != {"service", "kind", "until", "factor"}:
        raise OfferError(f"{self.path} holds an entry that is not an offer: {entry!r}")
      noted.append(Offer(entry["service"], entry["kind"], parseMoment(entry["until"]), entry["factor"]))
    return noted

  def save(self, noted):
    os.makedirs(os.path.dirname(self.path), exist_ok=True)
    partial = self.path + ".partial"
    with open(partial, "w", encoding="utf-8") as stored:
      json.dump([{**dataclasses.asdict(offer), "until": offer.until.isoformat()} for offer in noted], stored, indent=2)
    os.replace(partial, self.path)

  def current(self, now):
    """The offers still open, soonest to end first."""
    with self.lock:
      return sorted((offer for offer in self.load() if offer.until > now), key=lambda offer: offer.until)

  def note(self, offer, now):
    if offer.until <= now:
      raise OfferError(f"{offer.until.isoformat()} has already passed")
    with self.lock:
      noted = [known for known in self.load() if known.until > now]
      if any(known.offerID == offer.offerID for known in noted):
        raise OfferError(f"{offer.offerID} is already noted")
      self.save([*noted, offer])
    log.info(f"noted {offer.offerID}")

  def forget(self, offerID):
    with self.lock:
      noted = self.load()
      kept = [offer for offer in noted if offer.offerID != offerID]
      if len(kept) == len(noted):
        raise OfferError(f"no offer {offerID!r}; there are {', '.join(offer.offerID for offer in noted) or 'none'}")
      self.save(kept)
    log.info(f"forgot {offerID}")

  def observeClaudeWeek(self, percent, resetsAt, now):
    """Takes one reading of Claude's week. A week emptied while its reset time stands was emptied by a free reset, so
    the noted one that ends soonest is forgotten. Returns whether one was used."""
    last, self.lastWeek = self.lastWeek, (percent, resetsAt)
    if last is None or abs((resetsAt - last[1]).total_seconds()) > sameWindowSeconds:
      return False
    if percent > emptiedPercent or last[0] - percent <= emptiedPercent:
      return False
    log.info(f"Claude's week fell from {last[0]:g}% to {percent:g}% with its reset time unchanged: a free reset was used")
    held = [offer for offer in self.current(now) if offer.service == "claude" and offer.kind == "reset"]
    if held:
      self.forget(held[0].offerID)
    return True
