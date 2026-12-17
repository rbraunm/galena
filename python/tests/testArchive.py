import gzip
import json
import os
import tempfile
import threading
import unittest

from galenaClient import archive


def entry(uuid, text):
  return json.dumps({"uuid": uuid, "message": text}).encode("utf-8")


class Archive(unittest.TestCase):
  def setUp(self):
    folder = tempfile.TemporaryDirectory()
    self.addCleanup(folder.cleanup)
    self.source = os.path.join(folder.name, "projects")
    self.target = os.path.join(folder.name, "archive")
    os.makedirs(os.path.join(self.source, "galena", "session", "subagents"))

  def write(self, name, lines, partial=b""):
    with open(os.path.join(self.source, name), "wb") as transcript:
      transcript.write(b"".join(line + b"\n" for line in lines) + partial)

  def append(self, name, lines):
    with open(os.path.join(self.source, name), "ab") as transcript:
      transcript.write(b"".join(line + b"\n" for line in lines))

  def archived(self, name):
    with gzip.open(os.path.join(self.target, name + ".gz"), "rb") as kept:
      return [line.rstrip(b"\n") for line in kept]

  def keeper(self):
    return archive.TranscriptArchive(self.source, self.target)

  def testAPassArchivesEveryTranscriptAtItsOwnPath(self):
    main = os.path.join("galena", "one.jsonl")
    helper = os.path.join("galena", "session", "subagents", "agent.jsonl")
    self.write(main, [entry("a", "hello"), entry("b", "there")])
    self.write(helper, [entry("c", "helping")])
    self.assertEqual(self.keeper().archiveAll(), 3)
    self.assertEqual(self.archived(main), [entry("a", "hello"), entry("b", "there")])
    self.assertEqual(self.archived(helper), [entry("c", "helping")])

  def testAnotherPassAddsOnlyWhatWasAppended(self):
    name = os.path.join("galena", "one.jsonl")
    self.write(name, [entry("a", "hello")])
    keeper = self.keeper()
    keeper.archiveAll()
    self.assertEqual(keeper.archiveAll(), 0)
    self.append(name, [entry("b", "there")])
    self.assertEqual(self.keeper().archiveAll(), 1)
    self.assertEqual(self.archived(name), [entry("a", "hello"), entry("b", "there")])

  def testALineStillBeingWrittenWaitsForItsNewline(self):
    name = os.path.join("galena", "one.jsonl")
    self.write(name, [entry("a", "hello")], partial=b'{"uuid": "b", "mess')
    self.assertEqual(self.keeper().archiveAll(), 1)
    self.write(name, [entry("a", "hello"), entry("b", "there")])
    self.assertEqual(self.keeper().archiveAll(), 1)
    self.assertEqual(self.archived(name), [entry("a", "hello"), entry("b", "there")])

  def testATranscriptRewrittenShorterKeepsWhatItLostAndAddsOnlyItsNewLines(self):
    name = os.path.join("galena", "one.jsonl")
    lines = [entry(str(index), "early talk " * 200) for index in range(40)]
    self.write(name, lines)
    self.keeper().archiveAll()
    self.write(name, [entry("summary", "what came before"), lines[-1], entry("next", "later talk")])
    self.assertEqual(self.keeper().archiveAll(), 2)
    self.assertEqual(self.archived(name), lines + [entry("summary", "what came before"), entry("next", "later talk")])

  def testLinesWithoutAUuidAreKnownByTheirContent(self):
    name = os.path.join("galena", "one.jsonl")
    plain = b'{"type": "progress", "step": 1}'
    self.write(name, [plain, entry("a", "hello")])
    self.keeper().archiveAll()
    self.write(name, [plain, b'{"type": "progress", "step": 2}'])
    self.assertEqual(self.keeper().archiveAll(), 1)
    self.assertEqual(self.archived(name), [plain, entry("a", "hello"), b'{"type": "progress", "step": 2}'])

  def testADeletedTranscriptStaysInTheArchive(self):
    name = os.path.join("galena", "one.jsonl")
    self.write(name, [entry("a", "hello")])
    self.keeper().archiveAll()
    os.remove(os.path.join(self.source, name))
    self.assertEqual(self.keeper().archiveAll(), 0)
    self.assertEqual(self.archived(name), [entry("a", "hello")])

  def testAnUnreadableIndexIsRefused(self):
    os.makedirs(self.target)
    with open(os.path.join(self.target, "index.json"), "w", encoding="utf-8") as index:
      index.write('{"galena/one.jsonl": {"offset": 5}}')
    with self.assertRaises(archive.ArchiveError):
      self.keeper()

  def testTheWatcherArchivesUntilStopped(self):
    name = os.path.join("galena", "one.jsonl")
    self.write(name, [entry("a", "hello")])
    stop = threading.Event()
    stop.set()
    archive.watchTranscripts(self.source, self.target, stop=stop)
    self.assertFalse(os.path.exists(os.path.join(self.target, name + ".gz")))
    watcher = threading.Thread(target=archive.watchTranscripts, args=(self.source, self.target), kwargs={"stop": stop, "poll": 0.02})
    stop.clear()
    with self.assertLogs("galena.archive", "INFO") as logged:
      watcher.start()
      watcher.join(0.3)
      stop.set()
      watcher.join(5)
    self.assertEqual(self.archived(name), [entry("a", "hello")])
    self.assertEqual(logged.output, ["INFO:galena.archive:archived 1 new transcript lines"])


if __name__ == "__main__":
  unittest.main()
