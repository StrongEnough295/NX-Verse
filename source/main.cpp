#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include <algorithm>
#include <switch.h>
#include <curl/curl.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

const std::string DEFAULT_SERVER_URL = "https://onrender.com";
std::string BASE_URL = DEFAULT_SERVER_URL;

const int CANVAS_W = 320;
const int CANVAS_H = 120;

enum ScreenMode {
    MODE_FEED,
    MODE_COMMUNITIES,
    MODE_COMMENTS,
    MODE_DRAWING
};

struct Community {
    std::string title_id;
    std::string name;
    bool followed;
};

struct Post {
    int id;
    std::string author_id;
    std::string username;
    std::string content;
    std::string drawing;
    int yeahs;
    bool yeahed;
    bool following;
    int comment_count;
};

struct Comment {
    int id;
    int parent_id;
    int depth;
    std::string username;
    std::string content;
};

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

bool point_in_rect(int px, int py, SDL_Rect r) {
    return px >= r.x && px <= (r.x + r.w) && py >= r.y && py <= (r.y + r.h);
}

size_t WriteCallback(void* contents, size_t size, size_t nmemb, std::string* s) {
    s->append((char*)contents, size * nmemb);
    return size * nmemb;
}

std::string http_get(const std::string& url) {
    CURL* curl = curl_easy_init();
    std::string response;
    if (curl) {
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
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
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload.c_str());
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 8L);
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

std::string load_username() {
    FILE* f = fopen("sdmc:/nxverse_user.txt", "r");
    char buf[64] = { 0 };
    if (f) {
        fgets(buf, sizeof(buf), f);
        fclose(f);
        if (strlen(buf) > 0) return std::string(buf);
    }
    return "SwitchUser";
}

void save_username(const std::string& name) {
    FILE* f = fopen("sdmc:/nxverse_user.txt", "w");
    if (f) {
        fputs(name.c_str(), f);
        fclose(f);
    }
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
        p.content = extract_str(obj, "content");
        p.drawing = extract_str(obj, "drawing");
        p.yeahs = extract_int(obj, "yeahs");
        p.yeahed = extract_int(obj, "yeahed") == 1;
        p.following = extract_int(obj, "following") == 1;
        p.comment_count = extract_int(obj, "comment_count");
        if (p.id > 0) list.push_back(p);
        pos = end + 1;
    }
    return list;
}

std::vector<Comment> fetch_comments(int post_id) {
    std::vector<Comment> list;
    std::string raw = http_get(BASE_URL + "/posts/" + std::to_string(post_id) + "/comments");
    size_t pos = 0;
    while ((pos = raw.find("{", pos)) != std::string::npos) {
        size_t end = raw.find("}", pos);
        if (end == std::string::npos) break;
        std::string obj = raw.substr(pos, end - pos + 1);
        Comment c;
        c.id = extract_int(obj, "id");
        c.parent_id = extract_int(obj, "parent_id");
        c.depth = extract_int(obj, "depth");
        c.username = extract_str(obj, "username");
        c.content = extract_str(obj, "content");
        if (c.id > 0) list.push_back(c);
        pos = end + 1;
    }
    return list;
}

std::string open_switch_keyboard(const char* header, const char* guide, const char* initial = "") {
    SwkbdConfig kbd;
    char out_text[256] = { 0 };
    if (R_SUCCEEDED(swkbdCreate(&kbd, 0))) {
        swkbdConfigMakePresetDefault(&kbd);
        swkbdConfigSetHeaderText(&kbd, header);
        swkbdConfigSetGuideText(&kbd, guide);
        if (strlen(initial) > 0) swkbdConfigSetInitialText(&kbd, initial);
        swkbdShow(&kbd, out_text, sizeof(out_text));
        swkbdClose(&kbd);
    }
    return std::string(out_text);
}

void draw_text(SDL_Renderer* ren, TTF_Font* font, const std::string& text, int x, int y, SDL_Color color) {
    if (text.empty() || !font) return;
    SDL_Surface* surf = TTF_RenderUTF8_Blended(font, text.c_str(), color);
    if (!surf) return;
    SDL_Texture* tex = SDL_CreateTextureFromSurface(ren, surf);
    SDL_Rect dst = { x, y, surf->w, surf->h };
    SDL_RenderCopy(ren, tex, NULL, &dst);
    SDL_DestroyTexture(tex);
    SDL_FreeSurface(surf);
}

void draw_button(SDL_Renderer* ren, TTF_Font* font, SDL_Rect box, const std::string& label, SDL_Color bg, SDL_Color fg) {
    SDL_SetRenderDrawColor(ren, bg.r, bg.g, bg.b, 255);
    SDL_RenderFillRect(ren, &box);
    SDL_SetRenderDrawColor(ren, 210, 215, 220, 255);
    SDL_RenderDrawRect(ren, &box);
    draw_text(ren, font, label, box.x + 12, box.y + (box.h - 20) / 2, fg);
}

void draw_miiverse_art(SDL_Renderer* ren, const std::string& data, int start_x, int start_y, int scale) {
    if ((int)data.size() < CANVAS_W * CANVAS_H) return;
    SDL_SetRenderDrawColor(ren, 20, 20, 20, 255);
    for (int y = 0; y < CANVAS_H; y++) {
        for (int x = 0; x < CANVAS_W; x++) {
            if (data[y * CANVAS_W + x] == '1') {
                SDL_Rect px = { start_x + x * scale, start_y + y * scale, scale, scale };
                SDL_RenderFillRect(ren, &px);
            }
        }
    }
}

int main(int argc, char* argv[]) {
    romfsInit();
    socketInitializeDefault();
    load_server_url();

    SDL_Init(SDL_INIT_VIDEO);
    TTF_Init();

    SDL_Window* win = SDL_CreateWindow("NX-Verse", 0, 0, 1280, 720, 0);
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    TTF_Font* font = TTF_OpenFont("romfs:/font.ttf", 24);
    TTF_Font* small_font = TTF_OpenFont("romfs:/font.ttf", 18);

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    hidInitializeTouchScreen();

    std::string device_id = get_system_device_id();
    std::string username = load_username();

    std::vector<Community> communities = fetch_communities(device_id);
    int comm_idx = 0;
    std::string active_title_id = communities.empty() ? "0000000000000000" : communities[0].title_id;
    std::string active_comm_name = communities.empty() ? "General Switch Plaza" : communities[0].name;

    bool following_feed = false;
    std::vector<Post> posts = fetch_posts(active_title_id, device_id, following_feed);
    int post_idx = 0;

    std::vector<Comment> comments;
    int comment_idx = 0;

    ScreenMode mode = MODE_FEED;
    std::string canvas(CANVAS_W * CANVAS_H, '0');
    int last_tx = -1, last_ty = -1;
    bool prev_touching = false;

    SDL_Color white = { 255, 255, 255, 255 };
    SDL_Color dark = { 40, 40, 40, 255 };
    SDL_Color gray = { 110, 110, 110, 255 };
    SDL_Color light_btn = { 245, 247, 250, 255 };
    SDL_Color theme_red = { 230, 0, 18, 255 };
    SDL_Color blue = { 30, 120, 220, 255 };
    SDL_Color dark_red = { 180, 20, 30, 255 };

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 kDown = padGetButtonsDown(&pad);
        if (kDown & HidNpadButton_Plus) break;

        HidTouchScreenState touch = { 0 };
        bool touching = (hidGetTouchScreenStates(&touch, 1) && touch.count > 0);
        int tx = touching ? (int)touch.touches[0].x : -1;
        int ty = touching ? (int)touch.touches[0].y : -1;
        bool tap = (touching && !prev_touching);
        prev_touching = touching;

        auto action_toggle_yeah = [&](int idx) {
            if (idx < 0 || idx >= (int)posts.size()) return;
            std::string payload = "{\"device_id\":\"" + escape_json(device_id) + "\"}";
            std::string res = http_post_json(BASE_URL + "/posts/" + std::to_string(posts[idx].id) + "/yeah", payload);
            posts[idx].yeahs = extract_int(res, "yeahs");
            posts[idx].yeahed = extract_int(res, "yeahed") == 1;
            };

        auto action_toggle_follow_user = [&](int idx) {
            if (idx < 0 || idx >= (int)posts.size()) return;
            if (posts[idx].author_id.empty() || posts[idx].author_id == device_id) return;
            std::string payload = "{\"follower_id\":\"" + escape_json(device_id) + "\",\"target_id\":\"" + escape_json(posts[idx].author_id) + "\"}";
            std::string res = http_post_json(BASE_URL + "/follow", payload);
            bool now_following = extract_int(res, "following") == 1;
            std::string target = posts[idx].author_id;
            for (auto& p : posts) {
                if (p.author_id == target) p.following = now_following;
            }
            };

        auto action_write_post = [&]() {
            std::string msg = open_switch_keyboard("Post to NX-Verse", "Write a message for this community...");
            if (!msg.empty()) {
                std::string payload = "{\"title_id\":\"" + active_title_id + "\",\"author_id\":\"" + escape_json(device_id) + "\",\"username\":\"" + escape_json(username) + "\",\"content\":\"" + escape_json(msg) + "\",\"drawing\":\"\"}";
                http_post_json(BASE_URL + "/posts", payload);
                following_feed = false;
                posts = fetch_posts(active_title_id, device_id, false);
                post_idx = 0;
            }
            };

        auto action_change_name = [&]() {
            std::string new_name = open_switch_keyboard("Set Display Name", "Enter your NX-Verse username", username.c_str());
            if (!new_name.empty()) {
                username = new_name;
                save_username(username);
            }
            };

        if (mode == MODE_FEED) {
            SDL_Rect btn_comm = { 15, 672, 165, 40 };
            SDL_Rect btn_feed = { 190, 672, 185, 40 };
            SDL_Rect btn_yeah = { 385, 672, 130, 40 };
            SDL_Rect btn_coms = { 525, 672, 160, 40 };
            SDL_Rect btn_post = { 695, 672, 135, 40 };
            SDL_Rect btn_draw = { 840, 672, 135, 40 };
            SDL_Rect btn_name = { 985, 672, 155, 40 };
            SDL_Rect btn_exit = { 1150, 672, 115, 40 };

            SDL_Rect btn_up = { 1175, 190, 75, 75 };
            SDL_Rect btn_dn = { 1175, 380, 75, 75 };

            if ((kDown & HidNpadButton_Down) && post_idx + 1 < (int)posts.size()) post_idx++;
            if ((kDown & HidNpadButton_Up) && post_idx > 0) post_idx--;
            if (tap && point_in_rect(tx, ty, btn_up) && post_idx > 0) post_idx--;
            if (tap && point_in_rect(tx, ty, btn_dn) && post_idx + 1 < (int)posts.size()) post_idx++;

            if ((kDown & HidNpadButton_L) || (tap && point_in_rect(tx, ty, btn_comm))) {
                communities = fetch_communities(device_id);
                mode = MODE_COMMUNITIES;
            }
            else if ((kDown & HidNpadButton_R) || (tap && point_in_rect(tx, ty, btn_feed))) {
                following_feed = !following_feed;
                posts = fetch_posts(active_title_id, device_id, following_feed);
                post_idx = 0;
            }
            else if ((kDown & HidNpadButton_A) || (tap && point_in_rect(tx, ty, btn_yeah))) {
                action_toggle_yeah(post_idx);
            }
            else if (kDown & HidNpadButton_ZR) {
                action_toggle_follow_user(post_idx);
            }
            else if ((kDown & HidNpadButton_ZL) || (tap && point_in_rect(tx, ty, btn_coms))) {
                if (!posts.empty()) {
                    comments = fetch_comments(posts[post_idx].id);
                    comment_idx = 0;
                    mode = MODE_COMMENTS;
                }
            }
            else if ((kDown & HidNpadButton_X) || (tap && point_in_rect(tx, ty, btn_post))) {
                action_write_post();
            }
            else if ((kDown & HidNpadButton_Y) || (tap && point_in_rect(tx, ty, btn_draw))) {
                mode = MODE_DRAWING;
                canvas.assign(CANVAS_W * CANVAS_H, '0');
                last_tx = last_ty = -1;
            }
            else if ((kDown & HidNpadButton_Minus) || (tap && point_in_rect(tx, ty, btn_name))) {
                action_change_name();
            }
            else if (tap && point_in_rect(tx, ty, btn_exit)) {
                break;
            }

            if (tap && !posts.empty()) {
                for (int i = 0; i < 2 && (post_idx + i) < (int)posts.size(); i++) {
                    int card_y = 95 + i * 275;
                    SDL_Rect card = { 140, card_y, 1000, 255 };
                    SDL_Rect card_yeah = { 165, card_y + 200, 185, 42 };
                    SDL_Rect card_comm = { 365, card_y + 200, 225, 42 };
                    SDL_Rect card_foll = { 610, card_y + 200, 185, 42 };

                    if (point_in_rect(tx, ty, card_yeah)) {
                        post_idx = post_idx + i;
                        action_toggle_yeah(post_idx);
                    }
                    else if (point_in_rect(tx, ty, card_comm)) {
                        post_idx = post_idx + i;
                        comments = fetch_comments(posts[post_idx].id);
                        comment_idx = 0;
                        mode = MODE_COMMENTS;
                    }
                    else if (point_in_rect(tx, ty, card_foll)) {
                        post_idx = post_idx + i;
                        action_toggle_follow_user(post_idx);
                    }
                    else if (point_in_rect(tx, ty, card)) {
                        post_idx = post_idx + i;
                    }
                }
            }

            SDL_SetRenderDrawColor(ren, 235, 238, 242, 255);
            SDL_RenderClear(ren);

            SDL_Rect header = { 0, 0, 1280, 70 };
            SDL_SetRenderDrawColor(ren, following_feed ? 45 : theme_red.r, following_feed ? 140 : theme_red.g, following_feed ? 210 : theme_red.b, 255);
            SDL_RenderFillRect(ren, &header);

            std::string title_bar = following_feed
                ? ("Activity Feed (Following)  |  User: " + username)
                : (active_comm_name + "  |  User: " + username);
            draw_text(ren, font, title_bar, 30, 20, white);

            if (posts.empty()) {
                std::string empty_msg = following_feed
                    ? "No posts from people you follow yet! Tap [Following] or press [R] to return."
                    : "No posts yet! Tap [Write] or [Draw] below to create the first post.";
                draw_text(ren, font, empty_msg, 240, 320, dark);
            }
            else {
                for (int i = 0; i < 2 && (post_idx + i) < (int)posts.size(); i++) {
                    Post& p = posts[post_idx + i];
                    int card_y = 95 + i * 275;

                    SDL_Rect card = { 140, card_y, 1000, 255 };
                    SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
                    SDL_RenderFillRect(ren, &card);

                    if (i == 0) {
                        SDL_SetRenderDrawColor(ren, theme_red.r, theme_red.g, theme_red.b, 255);
                        SDL_RenderDrawRect(ren, &card);
                    }

                    bool is_self = (p.author_id.empty() || p.author_id == device_id);
                    std::string author_tag = p.username;
                    if (is_self) author_tag += " (You)";
                    else if (p.following) author_tag += " [Following]";

                    draw_text(ren, font, author_tag, 170, card_y + 15, p.following ? blue : theme_red);

                    if (!p.drawing.empty()) {
                        draw_miiverse_art(ren, p.drawing, 170, card_y + 50, 1);
                    }
                    else {
                        draw_text(ren, font, p.content, 170, card_y + 60, dark);
                    }

                    SDL_Rect card_yeah = { 165, card_y + 200, 185, 42 };
                    SDL_Rect card_comm = { 365, card_y + 200, 225, 42 };
                    SDL_Rect card_foll = { 610, card_y + 200, 185, 42 };

                    std::string yeah_label = (p.yeahed ? "Un-Yeah! (" : "Yeah! (") + std::to_string(p.yeahs) + ")";
                    draw_button(ren, small_font, card_yeah, yeah_label, light_btn, p.yeahed ? blue : theme_red);
                    draw_button(ren, small_font, card_comm, "Comments (" + std::to_string(p.comment_count) + ")", light_btn, gray);
                    if (!is_self) {
                        draw_button(ren, small_font, card_foll, p.following ? "Unfollow" : "+ Follow", light_btn, blue);
                    }
                }

                draw_button(ren, font, btn_up, "Up", white, dark);
                draw_button(ren, font, btn_dn, "Dn", white, dark);
            }

            SDL_Rect footer = { 0, 665, 1280, 55 };
            SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
            SDL_RenderFillRect(ren, &footer);

            draw_button(ren, small_font, btn_comm, "[L] Communities", light_btn, dark);
            draw_button(ren, small_font, btn_feed, following_feed ? "[R] Community" : "[R] Following", light_btn, blue);
            draw_button(ren, small_font, btn_yeah, "[A] Yeah!", light_btn, theme_red);
            draw_button(ren, small_font, btn_coms, "[ZL] Replies", light_btn, dark);
            draw_button(ren, small_font, btn_post, "[X] Write", light_btn, theme_red);
            draw_button(ren, small_font, btn_draw, "[Y] Draw", light_btn, theme_red);
            draw_button(ren, small_font, btn_name, "[-] Name", light_btn, dark);
            draw_button(ren, small_font, btn_exit, "[+] Exit", light_btn, dark_red);

        }
        else if (mode == MODE_COMMUNITIES) {
            SDL_Rect btn_open = { 190, 672, 230, 40 };
            SDL_Rect btn_cfol = { 440, 672, 270, 40 };
            SDL_Rect btn_back = { 730, 672, 210, 40 };
            SDL_Rect btn_exit = { 960, 672, 130, 40 };
            SDL_Rect btn_up = { 1175, 190, 75, 75 };
            SDL_Rect btn_dn = { 1175, 380, 75, 75 };

            if ((kDown & HidNpadButton_Down) && comm_idx + 1 < (int)communities.size()) comm_idx++;
            if ((kDown & HidNpadButton_Up) && comm_idx > 0) comm_idx--;
            if (tap && point_in_rect(tx, ty, btn_up) && comm_idx > 0) comm_idx--;
            if (tap && point_in_rect(tx, ty, btn_dn) && comm_idx + 1 < (int)communities.size()) comm_idx++;

            auto open_selected_comm = [&]() {
                if (communities.empty()) return;
                active_title_id = communities[comm_idx].title_id;
                active_comm_name = communities[comm_idx].name;
                following_feed = false;
                posts = fetch_posts(active_title_id, device_id, false);
                post_idx = 0;
                mode = MODE_FEED;
                };

            auto toggle_comm_follow = [&](int idx) {
                if (idx < 0 || idx >= (int)communities.size()) return;
                std::string tid = communities[idx].title_id;
                std::string payload = "{\"device_id\":\"" + escape_json(device_id) + "\"}";
                std::string res = http_post_json(BASE_URL + "/communities/" + tid + "/follow", payload);
                communities[idx].followed = !communities[idx].followed;
                if (!res.empty() && res.find("\"followed\"") != std::string::npos) {
                    communities[idx].followed = (extract_int(res, "followed") == 1);
                }
                communities = fetch_communities(device_id);
                for (int j = 0; j < (int)communities.size(); j++) {
                    if (communities[j].title_id == tid) {
                        comm_idx = j;
                        break;
                    }
                }
                };

            if ((kDown & HidNpadButton_B) || (tap && point_in_rect(tx, ty, btn_back))) {
                mode = MODE_FEED;
            }
            else if ((kDown & HidNpadButton_A) || (tap && point_in_rect(tx, ty, btn_open))) {
                open_selected_comm();
            }
            else if ((kDown & HidNpadButton_ZR) || (tap && point_in_rect(tx, ty, btn_cfol))) {
                toggle_comm_follow(comm_idx);
            }
            else if (tap && point_in_rect(tx, ty, btn_exit)) {
                break;
            }

            int start = std::max(0, comm_idx - 6);
            if (tap) {
                for (int i = 0; i < 8 && (start + i) < (int)communities.size(); i++) {
                    int idx = start + i;
                    int row_y = 95 + i * 65;
                    SDL_Rect row = { 140, row_y, 820, 55 };
                    SDL_Rect fav_btn = { 970, row_y, 170, 55 };
                    if (point_in_rect(tx, ty, fav_btn)) {
                        toggle_comm_follow(idx);
                        break;
                    }
                    else if (point_in_rect(tx, ty, row)) {
                        comm_idx = idx;
                        open_selected_comm();
                        break;
                    }
                }
            }

            SDL_SetRenderDrawColor(ren, 235, 238, 242, 255);
            SDL_RenderClear(ren);
            SDL_Rect header = { 0, 0, 1280, 70 };
            SDL_SetRenderDrawColor(ren, theme_red.r, theme_red.g, theme_red.b, 255);
            SDL_RenderFillRect(ren, &header);
            draw_text(ren, font, "Communities Directory (Tap a game to open or Follow)", 30, 20, white);

            start = std::max(0, comm_idx - 6);
            for (int i = 0; i < 8 && (start + i) < (int)communities.size(); i++) {
                int idx = start + i;
                int row_y = 95 + i * 65;
                SDL_Rect row = { 140, row_y, 820, 55 };
                SDL_Rect fav_btn = { 970, row_y, 170, 55 };

                SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
                SDL_RenderFillRect(ren, &row);
                if (idx == comm_idx) {
                    SDL_SetRenderDrawColor(ren, theme_red.r, theme_red.g, theme_red.b, 255);
                    SDL_RenderDrawRect(ren, &row);
                }
                draw_text(ren, font, communities[idx].name, 165, row_y + 13, idx == comm_idx ? theme_red : dark);

                std::string f_label = communities[idx].followed ? "Following" : "+ Follow";
                draw_button(ren, small_font, fav_btn, f_label, white, communities[idx].followed ? blue : gray);
            }

            draw_button(ren, font, btn_up, "Up", white, dark);
            draw_button(ren, font, btn_dn, "Dn", white, dark);

            SDL_Rect footer = { 0, 665, 1280, 55 };
            SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
            SDL_RenderFillRect(ren, &footer);
            draw_button(ren, small_font, btn_open, "[A] Open Community", light_btn, theme_red);
            draw_button(ren, small_font, btn_cfol, "[ZR] Follow Community", light_btn, blue);
            draw_button(ren, small_font, btn_back, "[B] Back to Feed", light_btn, dark);
            draw_button(ren, small_font, btn_exit, "[+] Exit", light_btn, dark_red);

        }
        else if (mode == MODE_COMMENTS) {
            Post& current_post = posts[post_idx];
            SDL_Rect btn_addc = { 200, 672, 250, 40 };
            SDL_Rect btn_repc = { 470, 672, 320, 40 };
            SDL_Rect btn_back = { 810, 672, 220, 40 };
            SDL_Rect btn_up = { 1195, 230, 65, 70 };
            SDL_Rect btn_dn = { 1195, 400, 65, 70 };

            if ((kDown & HidNpadButton_Down) && comment_idx + 1 < (int)comments.size()) comment_idx++;
            if ((kDown & HidNpadButton_Up) && comment_idx > 0) comment_idx--;
            if (tap && point_in_rect(tx, ty, btn_up) && comment_idx > 0) comment_idx--;
            if (tap && point_in_rect(tx, ty, btn_dn) && comment_idx + 1 < (int)comments.size()) comment_idx++;

            auto add_top_comment = [&]() {
                std::string guide = "Comment on " + current_post.username + "'s post";
                std::string reply = open_switch_keyboard("Add Comment", guide.c_str());
                if (!reply.empty()) {
                    std::string payload = "{\"parent_id\":0,\"author_id\":\"" + escape_json(device_id) + "\",\"username\":\"" + escape_json(username) + "\",\"content\":\"" + escape_json(reply) + "\"}";
                    http_post_json(BASE_URL + "/posts/" + std::to_string(current_post.id) + "/comments", payload);
                    comments = fetch_comments(current_post.id);
                }
                };

            auto reply_selected_comment = [&]() {
                if (comments.empty()) return;
                int target_comment_id = comments[comment_idx].id;
                std::string guide = "Replying to " + comments[comment_idx].username;
                std::string reply = open_switch_keyboard("Reply to Comment", guide.c_str());
                if (!reply.empty()) {
                    std::string payload = "{\"parent_id\":" + std::to_string(target_comment_id) + ",\"author_id\":\"" + escape_json(device_id) + "\",\"username\":\"" + escape_json(username) + "\",\"content\":\"" + escape_json(reply) + "\"}";
                    http_post_json(BASE_URL + "/posts/" + std::to_string(current_post.id) + "/comments", payload);
                    comments = fetch_comments(current_post.id);
                }
                };

            if ((kDown & HidNpadButton_B) || (tap && point_in_rect(tx, ty, btn_back))) {
                posts = fetch_posts(active_title_id, device_id, following_feed);
                mode = MODE_FEED;
            }
            else if ((kDown & HidNpadButton_X) || (tap && point_in_rect(tx, ty, btn_addc))) {
                add_top_comment();
            }
            else if ((kDown & HidNpadButton_Y) || (tap && point_in_rect(tx, ty, btn_repc))) {
                reply_selected_comment();
            }

            int start = std::max(0, comment_idx - 4);
            if (tap && !comments.empty()) {
                for (int i = 0; i < 6 && (start + i) < (int)comments.size(); i++) {
                    int idx = start + i;
                    int indent = std::min(comments[idx].depth, 5) * 45;
                    int cy = 185 + i * 75;
                    SDL_Rect cbox = { 100 + indent, cy, 1080 - indent, 65 };
                    if (point_in_rect(tx, ty, cbox)) {
                        comment_idx = idx;
                        break;
                    }
                }
            }

            SDL_SetRenderDrawColor(ren, 235, 238, 242, 255);
            SDL_RenderClear(ren);
            SDL_Rect header = { 0, 0, 1280, 70 };
            SDL_SetRenderDrawColor(ren, theme_red.r, theme_red.g, theme_red.b, 255);
            SDL_RenderFillRect(ren, &header);
            draw_text(ren, font, current_post.username + "'s Post  |  Comments", 30, 20, white);

            SDL_Rect op_box = { 100, 85, 1080, 85 };
            SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
            SDL_RenderFillRect(ren, &op_box);
            std::string op_preview = current_post.drawing.empty() ? current_post.content : "[Hand-Drawn Post]";
            draw_text(ren, small_font, current_post.username + ": " + op_preview, 120, 115, dark);

            if (comments.empty()) {
                draw_text(ren, font, "No comments yet! Tap [Comment on Post] below to start.", 310, 340, gray);
            }
            else {
                start = std::max(0, comment_idx - 4);
                for (int i = 0; i < 6 && (start + i) < (int)comments.size(); i++) {
                    int idx = start + i;
                    Comment& c = comments[idx];
                    int indent = std::min(c.depth, 5) * 45;
                    int cy = 185 + i * 75;

                    SDL_Rect cbox = { 100 + indent, cy, 1080 - indent, 65 };
                    SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
                    SDL_RenderFillRect(ren, &cbox);
                    if (idx == comment_idx) {
                        SDL_SetRenderDrawColor(ren, theme_red.r, theme_red.g, theme_red.b, 255);
                        SDL_RenderDrawRect(ren, &cbox);
                    }

                    std::string prefix = (c.depth > 0) ? "> " : "";
                    draw_text(ren, small_font, prefix + c.username, 115 + indent, cy + 8, theme_red);
                    draw_text(ren, small_font, c.content, 115 + indent, cy + 33, dark);
                }

                draw_button(ren, small_font, btn_up, "Up", white, dark);
                draw_button(ren, small_font, btn_dn, "Dn", white, dark);
            }

            SDL_Rect footer = { 0, 665, 1280, 55 };
            SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
            SDL_RenderFillRect(ren, &footer);
            draw_button(ren, small_font, btn_addc, "[X] Comment on Post", light_btn, theme_red);
            draw_button(ren, small_font, btn_repc, "[Y] Reply to Selected Comment", light_btn, blue);
            draw_button(ren, small_font, btn_back, "[B] Back to Feed", light_btn, dark);

        }
        else if (mode == MODE_DRAWING) {
            int box_x = 160, box_y = 140, scale = 3;
            SDL_Rect btn_submit = { 280, 550, 230, 50 };
            SDL_Rect btn_clear = { 535, 550, 210, 50 };
            SDL_Rect btn_cancel = { 770, 550, 210, 50 };

            if (touching) {
                int cx = (tx - box_x) / scale;
                int cy = (ty - box_y) / scale;
                if (cx >= 0 && cx < CANVAS_W && cy >= 0 && cy < CANVAS_H) {
                    if (last_tx >= 0) {
                        int steps = std::max(abs(cx - last_tx), abs(cy - last_ty)) + 1;
                        for (int s = 0; s <= steps; s++) {
                            int ix = last_tx + (cx - last_tx) * s / steps;
                            int iy = last_ty + (cy - last_ty) * s / steps;
                            canvas[iy * CANVAS_W + ix] = '1';
                        }
                    }
                    else {
                        canvas[cy * CANVAS_W + cx] = '1';
                    }
                    last_tx = cx;
                    last_ty = cy;
                }
                else {
                    last_tx = last_ty = -1;
                }
            }
            else {
                last_tx = last_ty = -1;
            }

            if ((kDown & HidNpadButton_L) || (tap && point_in_rect(tx, ty, btn_clear))) {
                canvas.assign(CANVAS_W * CANVAS_H, '0');
            }
            if ((kDown & HidNpadButton_B) || (tap && point_in_rect(tx, ty, btn_cancel))) {
                mode = MODE_FEED;
            }
            if ((kDown & HidNpadButton_A) || (tap && point_in_rect(tx, ty, btn_submit))) {
                std::string payload = "{\"title_id\":\"" + active_title_id + "\",\"author_id\":\"" + escape_json(device_id) + "\",\"username\":\"" + escape_json(username) + "\",\"content\":\"\",\"drawing\":\"" + canvas + "\"}";
                http_post_json(BASE_URL + "/posts", payload);
                following_feed = false;
                posts = fetch_posts(active_title_id, device_id, false);
                post_idx = 0;
                mode = MODE_FEED;
            }

            SDL_SetRenderDrawColor(ren, 235, 238, 242, 255);
            SDL_RenderClear(ren);
            draw_text(ren, font, "Draw on the Touchscreen!", 480, 60, dark);

            SDL_Rect pad_bg = { box_x, box_y, CANVAS_W * scale, CANVAS_H * scale };
            SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
            SDL_RenderFillRect(ren, &pad_bg);
            draw_miiverse_art(ren, canvas, box_x, box_y, scale);

            draw_button(ren, small_font, btn_submit, "[A] Post Drawing", white, theme_red);
            draw_button(ren, small_font, btn_clear, "[L] Clear Canvas", white, dark);
            draw_button(ren, small_font, btn_cancel, "[B] Cancel", white, dark_red);
        }

        SDL_RenderPresent(ren);
    }

    if (font) TTF_CloseFont(font);
    if (small_font) TTF_CloseFont(small_font);
    TTF_Quit();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    socketExit();
    romfsExit();
    return 0;
}
