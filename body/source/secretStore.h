#pragma once

#include <string>
#include <utility>
#include <vector>

// Where a question's secret answer goes: an OpenBao KV v2 entry, written with the AppRole login kept in Windows
// Credential Manager under login. The body writes it itself, so the secret never crosses the command pipe.
struct SecretTarget {
  std::string address;
  std::string login;
  std::string path;
  bool replace = false;
};

using SecretEntry = std::vector<std::pair<std::string, std::string>>;

void checkSecretAddress(const std::string& address);
void checkSecretPath(const std::string& path);
void saveSecret(const SecretTarget& target, const SecretEntry& entry);
void wipe(std::string& text);
void wipe(SecretEntry& entry);
