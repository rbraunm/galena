#include "offers.h"

#include <algorithm>
#include <cctype>
#include <cwchar>
#include <limits>
#include <stdexcept>

#include "text.h"

namespace {

constexpr std::time_t never = std::numeric_limits<std::time_t>::max();
constexpr std::time_t daySeconds = 24 * 60 * 60;
constexpr std::size_t longestMoment = 10;
constexpr std::size_t longestFactor = 4;
const std::array<std::wstring, giftCount> giftNames = {L"Claude", L"Codex", L"Voice"};

struct Season {
  BoostSkin skin;
  int firstMonth;
  int lastMonth;
};

// A season may run over the new year. Outside them all the boost shows as the circle.
constexpr std::array<Season, 1> seasons = {{{BoostSkin::christmasLights, 12, 1}}};

std::tm localTime(std::time_t moment) {
  std::tm local{};
  if (localtime_s(&local, &moment) != 0) {
    throw std::runtime_error("the time " + std::to_string(moment) + " has no local time");
  }
  return local;
}

BoostSkin skinFor(std::time_t now) {
  const int month = localTime(now).tm_mon + 1;
  for (const Season& season : seasons) {
    const bool within = season.firstMonth <= season.lastMonth ? month >= season.firstMonth && month <= season.lastMonth
      : month >= season.firstMonth || month <= season.lastMonth;
    if (within) {
      return season.skin;
    }
  }
  return BoostSkin::circle;
}

std::wstring formatted(std::time_t moment, const wchar_t* format) {
  const std::tm local = localTime(moment);
  std::array<wchar_t, 64> words{};
  if (std::wcsftime(words.data(), words.size(), format, &local) == 0) {
    throw std::runtime_error("the time " + std::to_string(moment) + " could not be written out");
  }
  return words.data();
}

std::wstring clockTime(std::time_t moment) {
  return formatted(moment, L"%#I:%M %p");
}

bool lastDay(std::time_t until, std::time_t now) {
  return until - now <= daySeconds;
}

std::wstring giftWords(const std::wstring& name, int count, std::time_t until, std::time_t now) {
  const std::wstring held = count == 1 ? name + L" reset" : std::to_wstring(count) + L" " + name + L" resets";
  if (until == never) {
    return held;
  }
  if (lastDay(until, now)) {
    return held + L" \u00b7 use by " + clockTime(until);
  }
  const std::time_t days = (until - now) / daySeconds;
  return held + L" \u00b7 " + std::to_wstring(days) + (days == 1 ? L" day left" : L" days left");
}

bool wholeNumber(const std::string& text) {
  return !text.empty() && std::all_of(text.begin(), text.end(),
    [](char character) { return std::isdigit(static_cast<unsigned char>(character)) != 0; });
}

bool factorAboveOne(const std::string& text) {
  const std::size_t point = text.find('.');
  const bool number = wholeNumber(text.substr(0, point)) && (point == std::string::npos || wholeNumber(text.substr(point + 1)));
  return number && text.size() <= longestFactor && std::stof(text) > 1.0f;
}

}

std::size_t offerIndex(const std::string& name) {
  for (std::size_t index = 0; index < offerValueCount; ++index) {
    if (name == offerValueNames[index]) {
      return index;
    }
  }
  throw std::runtime_error("unknown offer value \"" + name + "\"; known: claudeResets,codexResets,voiceResets,claudeBoost");
}

std::time_t offerMoment(const std::string& subject, const std::string& text) {
  if (!wholeNumber(text) || text.size() > longestMoment) {
    throw std::runtime_error(subject + " takes times as whole seconds since 1970, not \"" + text + "\"");
  }
  return static_cast<std::time_t>(std::stoll(text));
}

OfferValue offerValue(std::size_t index, const std::string& subject, const std::string& text) {
  OfferValue value;
  if (text == "unknown") {
    return value;
  }
  value.known = true;
  if (text == "none") {
    return value;
  }
  if (index == claudeBoost) {
    const std::size_t split = text.find('@');
    if (split == std::string::npos || !factorAboveOne(text.substr(0, split))) {
      throw std::runtime_error(subject + " takes a factor above 1 and when it ends, as 2@1767484800, or none or unknown, not \""
        + text + "\"");
    }
    value.boost = Boost{text.substr(0, split), offerMoment(subject, text.substr(split + 1))};
    return value;
  }
  std::size_t start = 0;
  while (start <= text.size()) {
    const std::size_t end = std::min(text.find(',', start), text.size());
    const std::string moment = text.substr(start, end - start);
    value.resets.push_back(moment == "never" ? never : offerMoment(subject, moment));
    start = end + 1;
  }
  std::sort(value.resets.begin(), value.resets.end());
  return value;
}

std::string offerText(std::size_t index, const OfferValue& value) {
  if (!value.known) {
    return "unknown";
  }
  if (index == claudeBoost) {
    return value.boost ? value.boost->factor + "@" + std::to_string(value.boost->until) : "none";
  }
  std::string text;
  for (const std::time_t until : value.resets) {
    text += (text.empty() ? "" : ",") + (until == never ? std::string("never") : std::to_string(until));
  }
  return text.empty() ? "none" : text;
}

int openResets(const OfferValue& value, std::time_t now) {
  return static_cast<int>(std::count_if(value.resets.begin(), value.resets.end(), [now](std::time_t until) { return until > now; }));
}

std::wstring soonestResetEnd(const OfferValue& value, std::time_t now) {
  const auto soonest = std::upper_bound(value.resets.begin(), value.resets.end(), now);
  return soonest == value.resets.end() || *soonest == never ? std::wstring() : formatted(*soonest, L"%A, %B %#d at %#I:%M %p");
}

Offers offersFrom(const OfferValues& values, std::time_t now, const OfferMotion& motion) {
  Offers offers;
  for (std::size_t index = 0; index < giftCount; ++index) {
    GiftStack& gift = offers.gifts[index];
    gift.pill = motion.giftPills[index];
    gift.arriving = motion.arriving[index];
    gift.opening = motion.opening[index];
    gift.count = openResets(values[index], now);
    if (gift.count == 0) {
      continue;
    }
    const std::vector<std::time_t>& resets = values[index].resets;
    const auto soonest = std::upper_bound(resets.begin(), resets.end(), now);
    gift.lastDayCount = static_cast<int>(std::count_if(soonest, resets.end(), [now](std::time_t until) { return lastDay(until, now); }));
    gift.words = giftWords(giftNames[index], gift.count, *soonest, now);
    if (!motion.news[index].empty()) {
      gift.words = motion.news[index];
      gift.pill = 1.0f;
    }
  }
  const std::optional<Boost>& boost = values[claudeBoost].boost;
  if (boost && boost->until > now) {
    BoostSign sign;
    sign.skin = skinFor(now);
    sign.factor = widen(boost->factor) + L"\u00d7";
    sign.words = sign.factor + L" until " + (lastDay(boost->until, now) ? clockTime(boost->until) : formatted(boost->until, L"%b %#d"));
    sign.pill = motion.boostPill;
    sign.twinkles = motion.moving;
    offers.boost = sign;
  }
  return offers;
}
