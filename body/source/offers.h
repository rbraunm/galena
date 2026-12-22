#pragma once

#include <array>
#include <cstddef>
#include <ctime>
#include <optional>
#include <string>
#include <vector>

inline constexpr std::size_t giftCount = 3;
inline constexpr std::size_t claudeGift = 0;
inline constexpr std::size_t codexGift = 1;
inline constexpr std::size_t voiceGift = 2;
inline constexpr std::size_t offerValueCount = giftCount + 1;
inline constexpr std::size_t claudeBoost = giftCount;
inline constexpr std::array<const char*, offerValueCount> offerValueNames = {"claudeResets", "codexResets", "voiceResets", "claudeBoost"};
inline constexpr float arrivalSeconds = 1.0f;
inline constexpr float openingSeconds = 1.8f;

enum class BoostSkin { circle, christmasLights };

struct Boost {
  std::string factor;
  std::time_t until;
};

struct OfferValue {
  bool known = false;
  std::vector<std::time_t> resets;
  std::optional<Boost> boost;
};

using OfferValues = std::array<OfferValue, offerValueCount>;

struct GiftStack {
  int count = 0;
  int lastDayCount = 0;
  std::wstring words;
  float pill = 0.0f;
  std::optional<float> arriving;
  std::optional<float> opening;
};

struct BoostSign {
  BoostSkin skin = BoostSkin::circle;
  std::wstring factor;
  std::wstring words;
  float pill = 0.0f;
  bool twinkles = false;
};

struct Offers {
  std::array<GiftStack, giftCount> gifts;
  std::optional<BoostSign> boost;
};

struct OfferMotion {
  std::array<float, giftCount> giftPills{};
  std::array<std::optional<float>, giftCount> arriving;
  std::array<std::optional<float>, giftCount> opening;
  float boostPill = 0.0f;
  std::array<std::wstring, giftCount> news;
  bool moving = false;
};

std::size_t offerIndex(const std::string& name);
std::time_t offerMoment(const std::string& subject, const std::string& text);
OfferValue offerValue(std::size_t index, const std::string& subject, const std::string& text);
std::string offerText(std::size_t index, const OfferValue& value);
int openResets(const OfferValue& value, std::time_t now);
std::wstring soonestResetEnd(const OfferValue& value, std::time_t now);
Offers offersFrom(const OfferValues& values, std::time_t now, const OfferMotion& motion);
