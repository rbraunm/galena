#include "pets.h"

#include <stdexcept>

std::size_t petValueIndex(const std::string& name) {
  for (std::size_t index = 0; index < petValueCount; ++index) {
    if (name == petValueNames[index]) {
      return index;
    }
  }
  throw std::runtime_error("unknown pet value \"" + name + "\"; known: codexSession,codexWeek,voice");
}

Pets petsFrom(const PetValues& values, const UsageSettings& settings, bool awake, bool speaking, const PetMotion& motion) {
  Pets pets;
  pets.awake = awake;
  pets.speaking = speaking;
  CodexPet& codex = pets.codex;
  codex.session = values[petValueIndex("codexSession")];
  codex.week = values[petValueIndex("codexWeek")];
  if (codex.session) {
    codex.sessionBand = usageBand(*codex.session, settings);
  }
  if (codex.week) {
    codex.weekBand = usageBand(*codex.week, settings);
  }
  codex.brightness = motion.weekBrightness;
  codex.pill = motion.codexPill;
  codex.zoomies = awake ? motion.zoomies : std::nullopt;
  VoicePet& voice = pets.voice;
  voice.used = values[petValueIndex("voice")];
  if (voice.used) {
    voice.band = usageBand(*voice.used, settings);
  }
  voice.pill = motion.voicePill;
  voice.rewind = awake ? motion.rewind : std::nullopt;
  voice.rewindFrom = motion.rewindFrom;
  return pets;
}
