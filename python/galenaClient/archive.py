"""A long-term archive of this machine's Claude Code transcripts. Claude Code deletes old transcripts and can rewrite a
long one shorter, losing what it held; the archive keeps every line it has ever seen. Each transcript (a JSONL file
under ~/.claude/projects) has a gzip file of its own in the archive, at the same relative path, that only grows: each
pass appends, as a new gzip member, the lines added since the last pass. A transcript that grew is read on from where
the last pass stopped; one that shrank or changed at its start is read whole, and only its lines not already archived,
known by their uuid or else by their content, are added. A line still being written (no newline yet) waits."""
import dataclasses
import gzip
import hashlib
import json
import logging
import os
import threading

log = logging.getLogger("galena.archive")
headBytes = 4096
indexName = "index.json"
pollSeconds = 60.0


class ArchiveError(Exception):
  pass


def transcriptsFolder():
  return os.path.join(os.path.expanduser("~"), ".claude", "projects")


def archiveFolder():
  return os.path.join(os.environ["LOCALAPPDATA"], "galena", "transcripts")


def logPath():
  return os.path.join(os.environ["LOCALAPPDATA"], "galena", "logs", "archive.log")


def lineKey(line):
  """A line's uuid when it has one, otherwise a digest of its bytes."""
  try:
    entry = json.loads(line)
  except ValueError:
    entry = None
  if isinstance(entry, dict) and isinstance(entry.get("uuid"), str):
    return "uuid:" + entry["uuid"]
  return "sha1:" + hashlib.sha1(line).hexdigest()


def headDigest(path, length):
  with open(path, "rb") as transcript:
    return hashlib.sha1(transcript.read(length)).hexdigest()


@dataclasses.dataclass
class Place:
  offset: int
  head: str


class TranscriptArchive:
  def __init__(self, source, target):
    self.source = source
    self.target = target
    self.indexPath = os.path.join(target, indexName)
    self.places = {}
    if os.path.exists(self.indexPath):
      try:
        with open(self.indexPath, encoding="utf-8") as index:
          stored = json.load(index)
        self.places = {name: Place(entry["offset"], entry["head"]) for name, entry in stored.items()}
      except (ValueError, KeyError, TypeError) as error:
        raise ArchiveError(f"the archive index {self.indexPath} cannot be read: {error}") from error

  def archivePath(self, name):
    return os.path.join(self.target, name + ".gz")

  def archivedKeys(self, name):
    path = self.archivePath(name)
    if not os.path.exists(path):
      return set()
    with gzip.open(path, "rb") as archived:
      return {lineKey(line.rstrip(b"\n")) for line in archived}

  def archiveOne(self, name):
    """Appends the transcript's new complete lines; returns how many were added."""
    path = os.path.join(self.source, name)
    size = os.path.getsize(path)
    place = self.places.get(name)
    continues = (place is not None and size >= place.offset
      and headDigest(path, min(place.offset, headBytes)) == place.head)
    if continues and size == place.offset:
      return 0
    start = place.offset if continues else 0
    known = None if continues else self.archivedKeys(name)
    consumed = start
    added = 0
    archived = None
    member = None
    try:
      with open(path, "rb") as transcript:
        transcript.seek(start)
        for line in transcript:
          if not line.endswith(b"\n"):
            break
          consumed += len(line)
          body = line.rstrip(b"\r\n")
          if not body:
            continue
          if known is not None:
            key = lineKey(body)
            if key in known:
              continue
            known.add(key)
          if member is None:
            target = self.archivePath(name)
            os.makedirs(os.path.dirname(target), exist_ok=True)
            archived = open(target, "ab")
            member = gzip.GzipFile(fileobj=archived, mode="wb")
          member.write(body + b"\n")
          added += 1
    finally:
      if member is not None:
        member.close()
        archived.close()
    self.places[name] = Place(consumed, headDigest(path, min(consumed, headBytes)))
    return added

  def transcriptNames(self):
    names = []
    for folder, _, files in os.walk(self.source):
      for file in files:
        if file.endswith(".jsonl"):
          names.append(os.path.relpath(os.path.join(folder, file), self.source))
    return sorted(names)

  def saveIndex(self):
    os.makedirs(self.target, exist_ok=True)
    partial = self.indexPath + ".partial"
    with open(partial, "w", encoding="utf-8") as index:
      json.dump({name: dataclasses.asdict(place) for name, place in self.places.items()}, index)
    os.replace(partial, self.indexPath)

  def archiveAll(self):
    """One pass over every transcript; returns how many lines were added in all."""
    added = 0
    for name in self.transcriptNames():
      try:
        added += self.archiveOne(name)
      except OSError as error:
        log.warning(f"the transcript {name} was not archived this pass: {error}")
    self.saveIndex()
    return added


def watchTranscripts(source=None, target=None, stop=None, poll=pollSeconds):
  """Archives the transcripts every poll seconds until stop is set."""
  stop = stop or threading.Event()
  archive = TranscriptArchive(source or transcriptsFolder(), target or archiveFolder())
  while not stop.is_set():
    added = archive.archiveAll()
    if added:
      log.info(f"archived {added} new transcript lines")
    stop.wait(poll)
