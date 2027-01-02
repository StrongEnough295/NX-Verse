#include "nxverse.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <map>
#include <sys/stat.h>
#include <SDL2/SDL_image.h>

static std::map<std::string, SDL_Texture*> avatar_tex_cache;
static std::map<std::string, bool> avatar_tex_failed;

static std::string bytes_to_hex(const u8* data, size_t len) {
    static const char hex_chars[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; i++) {
        out.push_back(hex_chars[(data[i] >> 4) & 0x0F]);
        out.push_back(hex_chars[data[i] & 0x0F]);
    }
    return out;
}

static std::string charinfo_to_studio_hex(const u8* raw, size_t len) {
    if (len < 0x57) return "";
    u8 studio[46] = {
        raw[0x4A], raw[0x4B], raw[0x2A], raw[0x37], raw[0x35], raw[0x38],
        raw[0x36], raw[0x34], raw[0x39], raw[0x3A], raw[0x3E], raw[0x3C],
        raw[0x3F], raw[0x3D], raw[0x3B], raw[0x40], raw[0x41],
        raw[0x2E], raw[0x30], raw[0x2D], raw[0x2F],
        raw[0x27], raw[0x28], raw[0x50], raw[0x51], raw[0x4F], raw[0x52],
        raw[0x32], raw[0x33], raw[0x31], raw[0x29], raw[0x54], raw[0x53],
        raw[0x55], raw[0x56], raw[0x48], raw[0x46], raw[0x47], raw[0x45],
        raw[0x49], raw[0x4D], raw[0x4C], raw[0x4E], raw[0x43],
        raw[0x42], raw[0x44]
    };
    u8 encoded[47];
    encoded[0] = 0x00;
    u8 prev = 0x00;
    for (int i = 0; i < 46; i++) {
        u8 cur = (u8)((7 + (studio[i] ^ prev)) & 0xFF);
        encoded[i + 1] = cur;
        prev = cur;
    }
    return bytes_to_hex(encoded, 47);
}

std::string get_system_device_id() {
    SetSysSerialNumber serial = { 0 };
    if (R_SUCCEEDED(setsysInitialize())) {
        setsysGetSerialNumber(&serial);
        setsysExit();
    }
    if (strlen(serial.number) > 0 && strcmp(serial.number, "XAW00000000000") != 0 && strcmp(serial.number, "RYU00000000000") != 0) {
        return std::string(serial.number);
    }
    FILE* f = fopen("sdmc:/nxverse_id.txt", "r");
    char buf[64] = { 0 };
    if (f) {
        fgets(buf, sizeof(buf), f);
        fclose(f);
        if (strlen(buf) > 0) return std::string(buf);
    }
    srand(svcGetSystemTick());
    snprintf(buf, sizeof(buf), "NX-%08X%08X", rand(), rand());
    f = fopen("sdmc:/nxverse_id.txt", "w");
    if (f) {
        fputs(buf, f);
        fclose(f);
    }
    return std::string(buf);
}

std::string load_username(const std::string& fallback) {
    FILE* f = fopen("sdmc:/nxverse_user.txt", "r");
    char buf[64] = { 0 };
    if (f) {
        fgets(buf, sizeof(buf), f);
        fclose(f);
        if (strlen(buf) > 0) return std::string(buf);
    }
    return fallback;
}

void save_username(const std::string& name) {
    FILE* f = fopen("sdmc:/nxverse_user.txt", "w");
    if (f) {
        fputs(name.c_str(), f);
        fclose(f);
    }
}

std::string load_switch_account_avatar(std::string& out_nickname) {
    std::string b64;
    if (R_SUCCEEDED(accountInitialize(AccountServiceType_Application))) {
        AccountUid uid = { 0 };
        if (R_FAILED(accountGetPreselectedUser(&uid))) {
            accountGetLastOpenedUser(&uid);
        }
        if (accountUidIsValid(&uid)) {
            AccountProfile prof;
            if (R_SUCCEEDED(accountGetProfile(&prof, uid))) {
                AccountProfileBase base;
                AccountUserData udata;
                if (R_SUCCEEDED(accountProfileGet(&prof, &udata, &base))) {
                    if (strlen(base.nickname) > 0) out_nickname = std::string(base.nickname);
                }
                u32 img_size = 0;
                if (R_SUCCEEDED(accountProfileGetImageSize(&prof, &img_size)) && img_size > 0 && img_size < 131072) {
                    std::vector<u8> jpg(img_size);
                    u32 actual = 0;
                    if (R_SUCCEEDED(accountProfileLoadImage(&prof, jpg.data(), img_size, &actual)) && actual > 0) {
                        b64 = base64_encode(jpg.data(), actual);
                    }
                }
                accountProfileClose(&prof);
            }
        }
        accountExit();
    }
    return b64;
}

std::vector<SystemMii> load_system_miis() {
    std::vector<SystemMii> list;
    MiiDatabase db;
    if (R_SUCCEEDED(miiInitialize(MiiServiceType_User))) {
        if (R_SUCCEEDED(miiOpenDatabase(&db, MiiSpecialKeyCode_Normal))) {
            s32 count = 0;
            MiiCharInfo chars[20];
            if (R_SUCCEEDED(miiDatabaseGet1(&db, MiiSourceFlag_Database, chars, 20, &count))) {
                for (s32 i = 0; i < count; i++) {
                    char utf8_name[64] = { 0 };
                    utf16_to_utf8((uint8_t*)utf8_name, chars[i].mii_name, sizeof(utf8_name) - 1);
                    SystemMii m;
                    m.name = strlen(utf8_name) > 0 ? std::string(utf8_name) : ("Mii " + std::to_string(i + 1));
                    m.color = chars[i].mii_color;
                    m.studio_hex = charinfo_to_studio_hex((const u8*)&chars[i], sizeof(MiiCharInfo));
                    list.push_back(m);
                }
            }
            miiDatabaseClose(&db);
        }
        miiExit();
    }
    return list;
}

std::string fetch_mii_studio_b64(const std::string& studio_hex) {
    if (studio_hex.size() < 90) return "";
    mkdir("sdmc:/nxverse_cache", 0777);
    std::string cache_path = "sdmc:/nxverse_cache/" + studio_hex.substr(0, 24) + ".png";
    FILE* f = fopen(cache_path.c_str(), "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz > 100 && sz < 131072) {
            std::vector<u8> buf(sz);
            fread(buf.data(), 1, sz, f);
            fclose(f);
            return base64_encode(buf.data(), buf.size());
        }
        fclose(f);
    }
    std::string url = "https://nintendo.com" + studio_hex + "&type=face&width=128&instanceCount=1";
    std::string png = http_get(url);
    if (png.size() > 100 && (unsigned char)png[0] == 0x89 && png[1] == 'P') {
        FILE* out = fopen(cache_path.c_str(), "wb");
        if (out) {
            fwrite(png.data(), 1, png.size(), out);
            fclose(out);
        }
        return base64_encode((const u8*)png.data(), png.size());
    }
    return "";
}

static void draw_circle(SDL_Renderer* ren, int cx, int cy, int r, SDL_Color c) {
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, 255);
    for (int dy = -r; dy <= r; dy++) {
        int dx = (int)sqrt((double)(r * r - dy * dy));
        SDL_RenderDrawLine(ren, cx - dx, cy + dy, cx + dx, cy + dy);
    }
}

void draw_user_avatar(SDL_Renderer* ren, const std::string& cache_key, const std::string& b64, int x, int y, int size) {
    if (!b64.empty() && !avatar_tex_failed[cache_key]) {
        auto it = avatar_tex_cache.find(cache_key);
        if (it != avatar_tex_cache.end() && it->second) {
            SDL_Rect dst = { x, y, size, size };
            SDL_RenderCopy(ren, it->second, NULL, &dst);
            return;
        }
        std::vector<u8> raw = base64_decode(b64);
        if (raw.size() > 32) {
            SDL_RWops* rw = SDL_RWFromConstMem(raw.data(), (int)raw.size());
            if (rw) {
                SDL_Texture* tex = IMG_LoadTexture_RW(ren, rw, 1);
                if (tex) {
                    avatar_tex_cache[cache_key] = tex;
                    SDL_Rect dst = { x, y, size, size };
                    SDL_RenderCopy(ren, tex, NULL, &dst);
                    return;
                }
            }
        }
        avatar_tex_failed[cache_key] = true;
    }

    int cx = x + size / 2;
    int cy = y + size / 2 + 2;
    int r = (size / 2) - 4;
    SDL_Color skin = { 245, 200, 165, 255 };
    draw_circle(ren, cx, cy, r, skin);
    draw_circle(ren, cx - r / 3, cy - 1, std::max(2, r / 7), { 30, 30, 30, 255 });
    draw_circle(ren, cx + r / 3, cy - 1, std::max(2, r / 7), { 30, 30, 30, 255 });
}

void cleanup_avatar_cache() {
    for (auto& kv : avatar_tex_cache) {
        if (kv.second) SDL_DestroyTexture(kv.second);
    }
    avatar_tex_cache.clear();
}
