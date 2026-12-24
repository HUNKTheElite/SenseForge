#include "update_info.h"
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../../third_party/stb_image.h"
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sstream>

namespace sf {

int compareVersions(const std::string& a, const std::string& b) {
    auto read = [](const std::string& s, long v[3]) {
        size_t i = !s.empty() && (s[0] == 'v' || s[0] == 'V') ? 1 : 0;
        v[0] = v[1] = v[2] = 0;
        for (int k = 0; k < 3 && i < s.size() && std::isdigit((unsigned char)s[i]); ++k) {
            while (i < s.size() && std::isdigit((unsigned char)s[i]) && v[k] < 100000) v[k] = v[k] * 10 + (s[i++] - '0');
            if (i < s.size() && s[i] == '.') ++i; else break;
        }
    };
    long x[3], y[3];
    read(a, x);
    read(b, y);
    for (int k = 0; k < 3; ++k) if (x[k] != y[k]) return x[k] < y[k] ? -1 : 1;
    return 0;
}

namespace {
// Just enough JSON: objects, arrays, strings, numbers, literals.
struct J {
    enum T { Null, Str, Num, Bool, Arr, Obj } t = Null;
    std::string s;
    std::vector<J> a;
    std::map<std::string, J> o;
    const J& operator[](const char* k) const { static const J none; auto i = o.find(k); return i == o.end() ? none : i->second; }
};
struct Reader {
    const std::string& d;
    size_t i = 0;
    void ws() { while (i < d.size() && std::isspace((unsigned char)d[i])) ++i; }
    bool str(std::string& out) {
        if (i >= d.size() || d[i] != '"') return false;
        for (++i; i < d.size() && d[i] != '"'; ++i) {
            if (d[i] != '\\') { out += d[i]; continue; }
            if (++i >= d.size()) return false;
            char c = d[i];
            if (c == 'n') out += '\n';
            else if (c == 't') out += '\t';
            else if (c == 'r' || c == 'b' || c == 'f') {}
            else if (c == 'u') { if (i + 4 >= d.size()) return false; i += 4; out += '?'; }
            else out += c;
        }
        if (i >= d.size()) return false;
        ++i;
        return true;
    }
    bool value(J& v, int depth) {
        if (depth > 24) return false;
        ws();
        if (i >= d.size()) return false;
        if (d[i] == '"') { v.t = J::Str; return str(v.s); }
        if (d[i] == '{' || d[i] == '[') {
            bool obj = d[i] == '{';
            char end = obj ? '}' : ']';
            v.t = obj ? J::Obj : J::Arr;
            ++i;
            ws();
            if (i < d.size() && d[i] == end) { ++i; return true; }
            while (true) {
                std::string k;
                if (obj) { ws(); if (!str(k)) return false; ws(); if (i >= d.size() || d[i++] != ':') return false; }
                J c;
                if (!value(c, depth + 1)) return false;
                if (obj) v.o[k] = std::move(c); else v.a.push_back(std::move(c));
                ws();
                if (i >= d.size()) return false;
                if (d[i] == ',') { ++i; continue; }
                return d[i++] == end;
            }
        }
        size_t b = i;
        while (i < d.size() && !std::strchr(",]} \t\r\n", d[i])) ++i;
        v.s = d.substr(b, i - b);
        v.t = v.s == "true" || v.s == "false" ? J::Bool : v.s == "null" ? J::Null : J::Num;
        return i > b;
    }
};
bool startsWith(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }
bool endsWith(const std::string& s, const std::string& p) { return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0; }
} // namespace

bool parseRelease(const std::string& json, const std::string& prefix, ReleaseInfo& out) {
    J r;
    Reader rd{json};
    if (!rd.value(r, 0) || r.t != J::Obj) return false;
    if (r["draft"].s == "true" || r["prerelease"].s == "true") return false;
    ReleaseInfo x;
    x.version = r["tag_name"].s;
    if (!x.version.empty() && (x.version[0] == 'v' || x.version[0] == 'V')) x.version.erase(0, 1);
    auto isVersion = [](const std::string& v) {
        return !v.empty() && v.size() <= 20 && std::isdigit((unsigned char)v[0]) && v.find_first_not_of("0123456789.") == std::string::npos;
    };
    bool tagged = isVersion(x.version);   // otherwise the zip's own name says which version it is
    x.page = r["html_url"].s;
    for (auto& a : r["assets"].a) {
        const std::string &name = a["name"].s, &url = a["browser_download_url"].s, &dig = a["digest"].s;
        if (!endsWith(name, "-win64.zip") || !startsWith(url, prefix) || !startsWith(dig, "sha256:") || dig.size() != 71) continue;
        if (!tagged) {
            const std::string pre = "SenseForge-", post = "-win64.zip";
            if (!startsWith(name, pre) || name.size() <= pre.size() + post.size()) continue;
            x.version = name.substr(pre.size(), name.size() - pre.size() - post.size());
            if (!isVersion(x.version)) continue;
        }
        x.assetUrl = url;
        x.sha256 = dig.substr(7);
        for (auto& c : x.sha256) c = char(std::tolower((unsigned char)c));
        x.size = std::strtoull(a["size"].s.c_str(), nullptr, 10);
        out = x;
        return true;
    }
    return false;
}

static uint32_t zipCrc(const uint8_t* p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    static uint32_t t[256];
    if (!t[1]) for (uint32_t i = 0; i < 256; ++i) { uint32_t v = i; for (int k = 0; k < 8; ++k) v = (v >> 1) ^ (0xEDB88320u & (0u - (v & 1u))); t[i] = v; }
    while (n--) c = t[(c ^ *p++) & 255] ^ (c >> 8);
    return ~c;
}

bool unzip(const std::vector<uint8_t>& z, FileMap& out, std::string* err) {
    auto fail = [&](const char* m) { if (err) *err = m; out.clear(); return false; };
    auto u16 = [&](size_t o) { return uint32_t(z[o]) | (uint32_t(z[o + 1]) << 8); };
    auto u32 = [&](size_t o) { return u16(o) | (u16(o + 2) << 16); };
    if (z.size() < 22) return fail("not a zip file");
    size_t e = z.size() - 22;
    while (u32(e) != 0x06054b50) { if (e == 0 || z.size() - e > 66000) return fail("not a zip file"); --e; }
    size_t n = u16(e + 10), p = u32(e + 16);
    uint64_t total = 0;
    for (size_t i = 0; i < n; ++i) {
        if (p + 46 > z.size() || u32(p) != 0x02014b50) return fail("damaged zip directory");
        uint32_t method = u16(p + 10), crc = u32(p + 16), cs = u32(p + 20), us = u32(p + 24), nl = u16(p + 28), lo = u32(p + 42);
        if (p + 46 + nl > z.size()) return fail("damaged zip directory");
        std::string name(reinterpret_cast<const char*>(&z[p + 46]), nl);
        p += 46 + nl + u16(p + 30) + u16(p + 32);
        if (name.empty() || name.back() == '/') continue;
        if (name.find("..") != std::string::npos || name.find(':') != std::string::npos || name.find('\\') != std::string::npos || name[0] == '/')
            return fail("unsafe path in zip");
        if (!startsWith(name, "SenseForge/")) return fail("unexpected file in zip");
        name.erase(0, 11);
        total += us;
        if (total > 200u * 1024 * 1024) return fail("zip is too large");
        if (size_t(lo) + 30 > z.size() || u32(lo) != 0x04034b50) return fail("damaged zip entry");
        size_t data = size_t(lo) + 30 + u16(lo + 26) + u16(lo + 28);
        if (data + cs > z.size()) return fail("damaged zip entry");
        std::vector<uint8_t> f(us);
        if (method == 0) { if (cs != us) return fail("damaged zip entry"); if (us) std::memcpy(f.data(), &z[data], us); }
        else if (method == 8) {
            if (us && stbi_zlib_decode_noheader_buffer(reinterpret_cast<char*>(f.data()), int(us), reinterpret_cast<const char*>(&z[data]), int(cs)) != int(us))
                return fail("damaged zip entry");
        } else return fail("unsupported compression");
        if (zipCrc(f.data(), f.size()) != crc) return fail("checksum mismatch in zip");
        out[name] = std::move(f);
    }
    return !out.empty() || fail("empty zip");
}

std::string sha256Hex(const uint8_t* d, size_t len) {
    static const uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    auto rot = [](uint32_t v, int k) { return (v >> k) | (v << (32 - k)); };
    auto block = [&](const uint8_t* p) {
        uint32_t w[64], s[8];
        for (int i = 0; i < 16; ++i) w[i] = uint32_t(p[i*4]) << 24 | uint32_t(p[i*4+1]) << 16 | uint32_t(p[i*4+2]) << 8 | p[i*4+3];
        for (int i = 16; i < 64; ++i) w[i] = w[i-16] + (rot(w[i-15],7) ^ rot(w[i-15],18) ^ (w[i-15] >> 3)) + w[i-7] + (rot(w[i-2],17) ^ rot(w[i-2],19) ^ (w[i-2] >> 10));
        std::memcpy(s, h, sizeof s);
        for (int i = 0; i < 64; ++i) {
            uint32_t t1 = s[7] + (rot(s[4],6) ^ rot(s[4],11) ^ rot(s[4],25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + K[i] + w[i];
            uint32_t t2 = (rot(s[0],2) ^ rot(s[0],13) ^ rot(s[0],22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
            s[7] = s[6]; s[6] = s[5]; s[5] = s[4]; s[4] = s[3] + t1; s[3] = s[2]; s[2] = s[1]; s[1] = s[0]; s[0] = t1 + t2;
        }
        for (int i = 0; i < 8; ++i) h[i] += s[i];
    };
    size_t i = 0;
    for (; i + 64 <= len; i += 64) block(d + i);
    uint8_t tail[128] = {};
    size_t r = len - i, tl = r < 56 ? 64 : 128;
    if (r) std::memcpy(tail, d + i, r);
    tail[r] = 0x80;
    for (int k = 0; k < 8; ++k) tail[tl - 1 - size_t(k)] = uint8_t((uint64_t(len) * 8) >> (8 * k));
    block(tail);
    if (tl == 128) block(tail + 64);
    std::string o;
    for (uint32_t v : h) for (int k = 28; k >= 0; k -= 4) o += "0123456789abcdef"[(v >> k) & 15];
    return o;
}

std::map<std::string, std::string> parseShipped(const std::string& t) {
    std::map<std::string, std::string> m;
    std::istringstream in(t);
    std::string h, n;
    while (in >> h && std::getline(in >> std::ws, n)) {
        while (!n.empty() && (n.back() == '\r' || n.back() == ' ')) n.pop_back();
        if (h.size() == 64) m[n] = h;
    }
    return m;
}

bool mayReplaceProfile(const std::string& n, const std::string& cur, const std::map<std::string, std::string>& shipped) {
    if (cur.empty()) return true;      // new file
    auto i = shipped.find(n);
    return i != shipped.end() && i->second == cur;
}

} // namespace sf
