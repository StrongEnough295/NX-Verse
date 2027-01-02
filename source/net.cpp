#include "nxverse.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <curl/curl.h>

std::string BASE_URL = "https://nxverse.onrender.com";

static const char B64_CHARS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string base64_encode(const u8* data, size_t len) {
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (size_t i = 0; i < len; i += 3) {
        u32 v = (u32)data[i] << 16;
        if (i + 1 < len) v |= (u32)data[i + 1] << 8;
        if (i + 2 < len) v |= (u32)data[i + 2];
        out.push_back(B64_CHARS[(v >> 18) & 0x3F]);
        out.push_back(B64_CHARS[(v >> 12) & 0x3F]);
        out.push_back((i + 1 < len) ? B64_CHARS[(v >> 6) & 0x3F] : '=');
        out.push_back((i + 2 < len) ? B64_CHARS[v & 0x3F] : '=');
    }
    return out;
}

std::vector<u8> base64_decode(const std::string& in) {
    std::vector<int> T(256, -1);
    for (int i = 0; i < 64; i++) T[(u8)B64_CHARS[i]] = i;
    std::vector<u8> out;
    int val = 0, valb = -8;
    for (u8 c : in) {
        if (T[c] == -1) break;
        val = (val << 6) + T[c];
        valb += 6;
        if (valb >= 0) {
            out.push_back((u8)((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out;
}

void load_server_url() {
    FILE* f = fopen("sdmc:/nxverse_server.txt", "r");
    char buf[256] = { 0 };
    if (f) {
        if (fgets(buf, sizeof(buf), f)) {
            std::string s(buf);
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '/')) {
                s.pop_back();
            }
            if (!s.empty()) BASE_URL = s;
        }
        fclose(f);
    }
}

static size_t WriteCallback(void* contents, size_t size, size_t nmemb, std::string* s) {
    s->append((char*)contents, size * nmemb);
    return size * nmemb;
}

std::string http_get(const std::string& url) {
    CURL* curl = curl_easy_init();
    std::string response;
    if (curl) {
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0 (Nintendo Switch)");
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 8L);
        curl_easy_perform(curl);
        curl_easy_cleanup(curl);
    }
    return response;
}

std::string http_post_json(const std::string& url, const std::string& payload) {
    CURL* curl = curl_easy_init();
    std::string response;
    if (curl) {
        struct curl_slist* headers = NULL;
        headers = curl_slist_append(headers, "Content-Type: application/json");
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0 (Nintendo Switch)");
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload.c_str());
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
        curl_easy_perform(curl);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
    }
    return response;
}

std::string escape_json(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c >= 32) out += c;
    }
    return out;
}

std::string extract_str(const std::string& obj, const std::string& key) {
    std::string pattern = "\"" + key + "\":\"";
    size_t pos = obj.find(pattern);
    if (pos == std::string::npos) return "";
    pos += pattern.length();
    size_t end = obj.find("\"", pos);
    while (end != std::string::npos && obj[end - 1] == '\\') {
        end = obj.find("\"", end + 1);
    }
    return (end == std::string::npos) ? "" : obj.substr(pos, end - pos);
}

int extract_int(const std::string& obj, const std::string& key) {
    std::string pattern = "\"" + key + "\":";
    size_t pos = obj.find(pattern);
    if (pos == std::string::npos) return 0;
    pos += pattern.length();
    while (pos < obj.size() && obj[pos] == ' ') pos++;
    return atoi(obj.c_str() + pos);
}

std::vector<Community> fetch_communities(const std::string& device_id) {
    std::vector<Community> list;
    std::string raw = http_get(BASE_URL + "/communities?device_id=" + device_id);
    size_t pos = 0;
    while ((pos = raw.find("{", pos)) != std::string::npos) {
        size_t end = raw.find("}", pos);
        if (end == std::string::npos) break;
        std::string obj = raw.substr(pos, end - pos + 1);
        Community c;
        c.title_id = extract_str(obj, "title_id");
        c.name = extract_str(obj, "name");
        c.icon = extract_str(obj, "icon");
        if (c.icon.empty()) c.icon = "NSW";
        c.banner = extract_str(obj, "banner");
        if (c.banner.empty()) c.banner = "E60012";
        c.followed = extract_int(obj, "followed") == 1;
        if (!c.title_id.empty()) list.push_back(c);
        pos = end + 1;
    }
    return list;
}

std::vector<Post> fetch_posts(const std::string& title_id, const std::string& device_id, bool following_only) {
    std::vector<Post> list;
    std::string url = following_only
        ? (BASE_URL + "/posts?feed_for=" + device_id + "&device_id=" + device_id)
        : (BASE_URL + "/posts?title_id=" + title_id + "&device_id=" + device_id);
    std::string raw = http_get(url);
    size_t pos = 0;
    while ((pos = raw.find("{", pos)) != std::string::npos) {
        size_t end = raw.find("}", pos);
        if (end == std::string::npos) break;
        std::string obj = raw.substr(pos, end - pos + 1);
        Post p;
        p.id = extract_int(obj, "id");
        p.author_id = extract_str(obj, "author_id");
        p.username = extract_str(obj, "username");
        p.avatar_b64 = extract_str(obj, "avatar_b64");
        p.content = extract_str(obj, "content");
        p.drawing = extract_str(obj, "drawing");
        p.yeahs = extract_int(obj, "yeahs");
        p.yeahed = extract_int(obj, "yeahed") == 1;
        p.following = extract_int(obj, "following") == 1;
        if (p.id > 0) list.push_back(p);
        pos = end + 1;
    }
    return list;
}
