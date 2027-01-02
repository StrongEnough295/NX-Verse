#pragma once
#include <string>
#include <vector>
#include <switch.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

extern std::string BASE_URL;
const int CANVAS_W = 320;
const int CANVAS_H = 120;

enum ScreenMode {
    MODE_FEED,
    MODE_COMMUNITIES,
    MODE_DRAWING,
    MODE_PROFILE
};

struct SystemMii {
    std::string name;
    int color;
    std::string studio_hex;
};

struct Community {
    std::string title_id;
    std::string name;
    std::string icon;
    std::string banner;
    bool followed;
};

struct Post {
    int id;
    std::string author_id;
    std::string username;
    std::string avatar_b64;
    std::string content;
    std::string drawing;
    int yeahs;
    bool yeahed;
    bool following;
};

std::string base64_encode(const u8* data, size_t len);
std::vector<u8> base64_decode(const std::string& in);
std::string escape_json(const std::string& s);
std::string extract_str(const std::string& obj, const std::string& key);
int extract_int(const std::string& obj, const std::string& key);

void load_server_url();
std::string http_get(const std::string& url);
std::string http_post_json(const std::string& url, const std::string& payload);
std::vector<Community> fetch_communities(const std::string& device_id);
std::vector<Post> fetch_posts(const std::string& title_id, const std::string& device_id, bool following_only);

std::string get_system_device_id();
std::string load_username(const std::string& fallback);
void save_username(const std::string& name);
std::string load_switch_account_avatar(std::string& out_nickname);
std::vector<SystemMii> load_system_miis();
std::string fetch_mii_studio_b64(const std::string& studio_hex);
void draw_user_avatar(SDL_Renderer* ren, const std::string& cache_key, const std::string& b64, int x, int y, int size);
void cleanup_avatar_cache();

void run_nxverse_app();
