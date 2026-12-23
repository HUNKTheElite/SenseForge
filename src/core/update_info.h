// SenseForge - portable half of the updater: reading a GitHub release, comparing
// versions, unpacking the zip and deciding which files may be replaced.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace sf {

struct ReleaseInfo {
    std::string version;     // "1.4.1"
    std::string page;        // release page
    std::string assetUrl;    // the win64 zip
    std::string sha256;      // lower-case hex, published by GitHub for the asset
    uint64_t size = 0;
};

// -1 / 0 / 1. Accepts "v1.4", "1.4.0". Anything unreadable compares as 0.0.0.
int compareVersions(const std::string& a, const std::string& b);
// Reads the JSON of GitHub's "latest release" endpoint. False unless it holds a
// zip that lives under this project's own release downloads and has a checksum.
bool parseRelease(const std::string& json, const std::string& downloadPrefix, ReleaseInfo& out);

using FileMap = std::map<std::string, std::vector<uint8_t>>;
// Unpacks a zip in memory and drops the top "SenseForge/" folder. Rejects unsafe
// paths, damaged entries and anything over 200 MB in total.
bool unzip(const std::vector<uint8_t>& zip, FileMap& out, std::string* err = nullptr);

std::string sha256Hex(const uint8_t* data, size_t len);

// profiles/shipped.txt holds "<sha256> <file>" for each profile we shipped. A
// profile the person edited no longer matches, and an update leaves it alone.
std::map<std::string, std::string> parseShipped(const std::string& text);
bool mayReplaceProfile(const std::string& name, const std::string& currentSha, const std::map<std::string, std::string>& shipped);

} // namespace sf
