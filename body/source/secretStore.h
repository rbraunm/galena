#pragma once

#include <string>
#include <utility>
#include <vector>

// Where a question's secret answer goes, or where a secret it shows comes from: an OpenBao KV v2 entry, reached with the
// AppRole login Windows Credential Manager keeps under login. The body writes and reads it itself, so the secret never
// crosses the command pipe.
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
SecretEntry readSecret(const SecretTarget& target, const std::vector<std::string>& names);
void wipe(std::string& text);
void wipe(SecretEntry& entry);
