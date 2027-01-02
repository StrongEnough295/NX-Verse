#include "nxverse.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <map>
#include <algorithm>
#include <SDL2/SDL_image.h>

static std::map<std::string, SDL_Texture*> romfs_tex_cache;

static SDL_Texture* get_romfs_texture(SDL_Renderer* ren, const std::string& path) {
    auto it = romfs_tex_cache.find(path);
    if (it != romfs_tex_cache.end()) return it->second;
    SDL_Texture* tex = IMG_LoadTexture(ren, path.c_str());
    romfs_tex_cache[path] = tex;
    return tex;
}

static SDL_Color parse_hex_color(const std::string& hex, SDL_Color fallback) {
    if (hex.size() < 6) return fallback;
    unsigned int val = 0;
    if (sscanf(hex.c_str(), "%06x", &val) == 1) {
        return { (u8)((val >> 16) & 0xFF), (u8)((val >> 8) & 0xFF), (u8)(val & 0xFF), 255 };
    }
    return fallback;
}

static bool point_in_rect(int px, int py, SDL_Rect r) {
    return px >= r.x && px <= (r.x + r.w) && py >= r.y && py <= (r.y + r.h);
}

static std::string open_switch_keyboard(const char* header, const char* guide, const char* initial = "") {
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

static void draw_text(SDL_Renderer* ren, TTF_Font* font, const std::string& text, int x, int y, SDL_Color color) {
    if (text.empty() || !font) return;
    SDL_Surface* surf = TTF_RenderUTF8_Blended(font, text.c_str(), color);
    if (!surf) return;
    SDL_Texture* tex = SDL_CreateTextureFromSurface(ren, surf);
    SDL_Rect dst = { x, y, surf->w, surf->h };
    SDL_RenderCopy(ren, tex, NULL, &dst);
    SDL_DestroyTexture(tex);
    SDL_FreeSurface(surf);
}

static void draw_button(SDL_Renderer* ren, TTF_Font* font, SDL_Rect box, const std::string& label, SDL_Color bg, SDL_Color fg) {
    SDL_SetRenderDrawColor(ren, bg.r, bg.g, bg.b, 255);
    SDL_RenderFillRect(ren, &box);
    SDL_SetRenderDrawColor(ren, 210, 215, 220, 255);
    SDL_RenderDrawRect(ren, &box);
    draw_text(ren, font, label, box.x + 12, box.y + (box.h - 20) / 2, fg);
}

static void draw_community_banner_bar(SDL_Renderer* ren, TTF_Font* font, TTF_Font* small_font, const Community& c, bool following_feed) {
    SDL_Color white = { 255, 255, 255, 255 };
    SDL_Color blue = { 30, 120, 220, 255 };
    SDL_Color theme_red = { 230, 0, 18, 255 };
    SDL_Color bg = following_feed ? blue : parse_hex_color(c.banner, theme_red);

    SDL_Rect header = { 0, 0, 1280, 76 };
    SDL_SetRenderDrawColor(ren, bg.r, bg.g, bg.b, 255);
    SDL_RenderFillRect(ren, &header);

    if (!following_feed) {
        SDL_Texture* banner_tex = get_romfs_texture(ren, "romfs:/banners/" + c.title_id + ".png");
        if (banner_tex) {
            SDL_RenderCopy(ren, banner_tex, NULL, &header);
        }
        SDL_Rect icon_box = { 24, 12, 52, 52 };
        SDL_Texture* icon_tex = get_romfs_texture(ren, "romfs:/icons/" + c.title_id + ".png");
        if (icon_tex) {
            SDL_RenderCopy(ren, icon_tex, NULL, &icon_box);
        }
        else {
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 70);
            SDL_RenderFillRect(ren, &icon_box);
            SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
            SDL_RenderDrawRect(ren, &icon_box);
            draw_text(ren, small_font, c.icon, 30, 28, white);
        }
        draw_text(ren, font, c.name, 90, 24, white);
    }
    else {
        draw_text(ren, font, "Activity Feed (Following)", 30, 24, white);
    }
}

static void draw_community_row_icon(SDL_Renderer* ren, TTF_Font* small_font, const Community& c, int x, int y, int size) {
    SDL_Rect box = { x, y, size, size };
    SDL_Texture* icon_tex = get_romfs_texture(ren, "romfs:/icons/" + c.title_id + ".png");
    if (icon_tex) {
        SDL_RenderCopy(ren, icon_tex, NULL, &box);
        return;
    }
    SDL_Color bg = parse_hex_color(c.banner, { 230, 0, 18, 255 });
    SDL_SetRenderDrawColor(ren, bg.r, bg.g, bg.b, 255);
    SDL_RenderFillRect(ren, &box);
    draw_text(ren, small_font, c.icon, x + 4, y + (size - 18) / 2, { 255, 255, 255, 255 });
}

static void draw_miiverse_art(SDL_Renderer* ren, const std::string& data, int start_x, int start_y, int scale) {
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

static void paint_brush(std::string& canvas, int cx, int cy, int radius, char val) {
    for (int dy = -radius; dy <= radius; dy++) {
        for (int dx = -radius; dx <= radius; dx++) {
            if (dx * dx + dy * dy <= radius * radius) {
                int px = cx + dx;
                int py = cy + dy;
                if (px >= 0 && px < CANVAS_W && py >= 0 && py < CANVAS_H) {
                    canvas[py * CANVAS_W + px] = val;
                }
            }
        }
    }
}

void run_nxverse_app() {
    SDL_Window* win = SDL_CreateWindow("NX-Verse", 0, 0, 1280, 720, 0);
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    TTF_Font* font = TTF_OpenFont("romfs:/font.ttf", 24);
    TTF_Font* small_font = TTF_OpenFont("romfs:/font.ttf", 18);

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    hidInitializeTouchScreen();

    std::string device_id = get_system_device_id();
    std::string acc_nick = "SwitchUser";
    std::string active_avatar_b64 = load_switch_account_avatar(acc_nick);
    std::string username = load_username(acc_nick);
    std::vector<SystemMii> system_miis = load_system_miis();
    int mii_idx = 0;
    std::string profile_status = "";

    {
        std::string init_payload = "{\"device_id\":\"" + escape_json(device_id) + "\",\"username\":\"" + escape_json(username) + "\",\"avatar_b64\":\"" + escape_json(active_avatar_b64) + "\"}";
        std::string init_res = http_post_json(BASE_URL + "/profile", init_payload);
        if (extract_int(init_res, "ok") == 0 && !init_res.empty()) {
            username = "Player_" + device_id.substr(std::max(0, (int)device_id.size() - 4));
            save_username(username);
        }
    }

    std::vector<Community> communities = fetch_communities(device_id);
    int comm_idx = 0;
    Community active_comm = communities.empty()
        ? Community{ "0000000000000000", "General Switch Plaza", "NSW", "E60012", false }
    : communities[0];

    bool following_feed = false;
    std::vector<Post> posts = fetch_posts(active_comm.title_id, device_id, following_feed);
    int post_idx = 0;

    ScreenMode mode = MODE_FEED;
    std::string canvas(CANVAS_W * CANVAS_H, '0');
    int brush_radius = 1;
    bool eraser_mode = false;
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
                std::string payload = "{\"title_id\":\"" + active_comm.title_id + "\",\"author_id\":\"" + escape_json(device_id) + "\",\"username\":\"" + escape_json(username) + "\",\"avatar_b64\":\"" + escape_json(active_avatar_b64) + "\",\"content\":\"" + escape_json(msg) + "\",\"drawing\":\"\"}";
                http_post_json(BASE_URL + "/posts", payload);
                following_feed = false;
                posts = fetch_posts(active_comm.title_id, device_id, false);
                post_idx = 0;
            }
            };

        if (mode == MODE_FEED) {
            SDL_Rect btn_comm = { 35, 672, 185, 40 };
            SDL_Rect btn_feed = { 235, 672, 200, 40 };
            SDL_Rect btn_yeah = { 450, 672, 145, 40 };
            SDL_Rect btn_post = { 610, 672, 150, 40 };
            SDL_Rect btn_draw = { 775, 672, 150, 40 };
            SDL_Rect btn_prof = { 940, 672, 165, 40 };
            SDL_Rect btn_exit = { 1120, 672, 125, 40 };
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
                posts = fetch_posts(active_comm.title_id, device_id, following_feed);
                post_idx = 0;
            }
            else if ((kDown & HidNpadButton_A) || (tap && point_in_rect(tx, ty, btn_yeah))) {
                action_toggle_yeah(post_idx);
            }
            else if (kDown & HidNpadButton_ZR) {
                action_toggle_follow_user(post_idx);
            }
            else if ((kDown & HidNpadButton_X) || (tap && point_in_rect(tx, ty, btn_post))) {
                action_write_post();
            }
            else if ((kDown & HidNpadButton_Y) || (tap && point_in_rect(tx, ty, btn_draw))) {
                mode = MODE_DRAWING;
                canvas.assign(CANVAS_W * CANVAS_H, '0');
                eraser_mode = false;
                last_tx = last_ty = -1;
            }
            else if ((kDown & HidNpadButton_Minus) || (tap && point_in_rect(tx, ty, btn_prof))) {
                system_miis = load_system_miis();
                profile_status = "";
                mode = MODE_PROFILE;
            }
            else if (tap && point_in_rect(tx, ty, btn_exit)) {
                break;
            }

            if (tap && !posts.empty()) {
                for (int i = 0; i < 2 && (post_idx + i) < (int)posts.size(); i++) {
                    int card_y = 95 + i * 275;
                    SDL_Rect card = { 140, card_y, 1000, 255 };
                    SDL_Rect card_yeah = { 165, card_y + 200, 185, 42 };
                    SDL_Rect card_foll = { 370, card_y + 200, 185, 42 };

                    if (point_in_rect(tx, ty, card_yeah)) {
                        post_idx = post_idx + i;
                        action_toggle_yeah(post_idx);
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

            draw_community_banner_bar(ren, font, small_font, active_comm, following_feed);
            draw_user_avatar(ren, "self_" + device_id, active_avatar_b64, 1012, 12, 52);
            draw_text(ren, small_font, username, 1075, 28, white);

            SDL_Color banner_col = following_feed ? blue : parse_hex_color(active_comm.banner, theme_red);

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
                        SDL_SetRenderDrawColor(ren, banner_col.r, banner_col.g, banner_col.b, 255);
                        SDL_RenderDrawRect(ren, &card);
                    }

                    std::string av_key = p.author_id.empty() ? ("post_" + std::to_string(p.id)) : p.author_id;
                    draw_user_avatar(ren, av_key, p.avatar_b64, 160, card_y + 10, 52);

                    bool is_self = (p.author_id.empty() || p.author_id == device_id);
                    std::string author_tag = p.username;
                    if (is_self) author_tag += " (You)";
                    else if (p.following) author_tag += " [Following]";

                    draw_text(ren, font, author_tag, 224, card_y + 22, p.following ? blue : banner_col);

                    if (!p.drawing.empty()) {
                        draw_miiverse_art(ren, p.drawing, 170, card_y + 68, 1);
                    }
                    else {
                        draw_text(ren, font, p.content, 170, card_y + 78, dark);
                    }

                    SDL_Rect card_yeah = { 165, card_y + 200, 185, 42 };
                    SDL_Rect card_foll = { 370, card_y + 200, 185, 42 };

                    std::string yeah_label = (p.yeahed ? "Un-Yeah! (" : "Yeah! (") + std::to_string(p.yeahs) + ")";
                    draw_button(ren, small_font, card_yeah, yeah_label, light_btn, p.yeahed ? blue : banner_col);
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
            draw_button(ren, small_font, btn_post, "[X] Write", light_btn, theme_red);
            draw_button(ren, small_font, btn_draw, "[Y] Draw", light_btn, theme_red);
            draw_button(ren, small_font, btn_prof, "[-] Profile", light_btn, dark);
            draw_button(ren, small_font, btn_exit, "[+] Exit",
                light_btn, dark_red);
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
     active_comm = communities[comm_idx];
     following_feed = false;
     posts = fetch_posts(active_comm.title_id, device_id, false);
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
         draw_community_row_icon(ren, small_font, communities[idx], 150, row_y + 5, 45);
         draw_text(ren, font, communities[idx].name, 212, row_y + 13, idx == comm_idx ? theme_red : dark);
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
 else if (mode == MODE_PROFILE) {
         SDL_Rect btn_name = { 380, 210, 520, 48 };
         SDL_Rect btn_acc = { 380, 270, 520, 48 };
         SDL_Rect btn_mii = { 380, 330, 520, 48 };
         SDL_Rect btn_back = { 530, 580, 220, 50 };
         int total_miis = (int)system_miis.size();
         if ((kDown & HidNpadButton_Left) && total_miis > 0) mii_idx = (mii_idx + total_miis - 1) % total_miis;
         if ((kDown & HidNpadButton_Right) && total_miis > 0) mii_idx = (mii_idx + 1) % total_miis;
         auto sync_profile = [&](const std::string& new_name, const std::string& new_b64) {
             std::string payload = "{\"device_id\":\"" + escape_json(device_id) + "\",\"username\":\"" + escape_json(new_name) + "\",\"avatar_b64\":\"" + escape_json(new_b64) + "\"}";
             std::string res = http_post_json(BASE_URL + "/profile", payload);
             if (extract_int(res, "ok") == 1) {
                 username = extract_str(res, "username");
                 save_username(username);
                 if (!new_b64.empty()) active_avatar_b64 = new_b64;
                 cleanup_avatar_cache();
                 profile_status = "Profile & Avatar updated!";
             }
             else {
                 std::string err = extract_str(res, "error");
                 profile_status = err.empty() ? "Name already taken!" : err;
             }
             };
         if ((kDown & HidNpadButton_X) || (tap && point_in_rect(tx, ty, btn_name))) {
             std::string candidate = open_switch_keyboard("Reserve Unique Username", "Enter a unique NX-Verse name (max 20 chars)", username.c_str());
             if (!candidate.empty()) sync_profile(candidate, "");
         }
         if ((kDown & HidNpadButton_Y) || (tap && point_in_rect(tx, ty, btn_acc))) {
             std::string nick = username;
             std::string av = load_switch_account_avatar(nick);
             sync_profile(username, av);
         }
         if ((kDown & HidNpadButton_A) || (tap && point_in_rect(tx, ty, btn_mii))) {
             if (!system_miis.empty()) {
                 profile_status = "Fetching Mii portrait...";
                 std::string m_b64 = fetch_mii_studio_b64(system_miis[mii_idx].studio_hex);
                 if (!m_b64.empty()) {
                     sync_profile(username, m_b64);
                 }
                 else {
                     profile_status = "Could not reach Mii Studio (using Switch Account icon).";
                 }
             }
         }
         if ((kDown & HidNpadButton_B) || (tap && point_in_rect(tx, ty, btn_back))) {
             posts = fetch_posts(active_comm.title_id, device_id, following_feed);
             mode = MODE_FEED;
         }
         SDL_SetRenderDrawColor(ren, 235, 238, 242, 255);
         SDL_RenderClear(ren);
         SDL_Rect header = { 0, 0, 1280, 70 };
         SDL_SetRenderDrawColor(ren, theme_red.r, theme_red.g, theme_red.b, 255);
         SDL_RenderFillRect(ren, &header);
         draw_text(ren, font, "NX-Verse Profile & Official Avatar", 30, 20, white);
         draw_user_avatar(ren, "self_" + device_id, active_avatar_b64, 600, 92, 80);
         draw_text(ren, font, "Username: " + username, 490, 178, dark);
         draw_button(ren, small_font, btn_name, "[X] Reserve Custom Unique Username", white, theme_red);
         draw_button(ren, small_font, btn_acc, "[Y] Use Official Switch Account Icon", white, blue);
         if (!system_miis.empty()) {
             draw_button(ren, small_font, btn_mii, "[A] Use Mii Maker Portrait: < " + system_miis[mii_idx].name + " >", white, dark);
         }
         if (!profile_status.empty()) {
             draw_text(ren, small_font, profile_status, 430, 410, theme_red);
         }
         draw_button(ren, small_font, btn_back, "[B] Done & Return to Feed", white, dark);
         }
 else if (mode == MODE_DRAWING) {
             int box_x = 160, box_y = 145, scale = 3;
             SDL_Rect btn_s = { 160, 82, 120, 44 };
             SDL_Rect btn_m = { 295, 82, 120, 44 };
             SDL_Rect btn_lg = { 430, 82, 120, 44 };
             SDL_Rect btn_pen = { 770, 82, 160, 44 };
             SDL_Rect btn_eras = { 945, 82, 175, 44 };
             SDL_Rect btn_submit = { 280, 550, 230, 50 };
             SDL_Rect btn_clear = { 535, 550, 210, 50 };
             SDL_Rect btn_cancel = { 770, 550, 210, 50 };
             if (tap && point_in_rect(tx, ty, btn_s)) { brush_radius = 0; eraser_mode = false; }
             if (tap && point_in_rect(tx, ty, btn_m)) { brush_radius = 1; eraser_mode = false; }
             if (tap && point_in_rect(tx, ty, btn_lg)) { brush_radius = 2; eraser_mode = false; }
             if (tap && point_in_rect(tx, ty, btn_pen)) { eraser_mode = false; }
             if (tap && point_in_rect(tx, ty, btn_eras)) { eraser_mode = true; }
             if (kDown & HidNpadButton_ZR) brush_radius = (brush_radius + 1) % 3;
             if (kDown & HidNpadButton_R)  eraser_mode = !eraser_mode;
             char paint_val = eraser_mode ? '0' : '1';
             if (touching) {
                 int cx = (tx - box_x) / scale;
                 int cy = (ty - box_y) / scale;
                 if (cx >= 0 && cx < CANVAS_W && cy >= 0 && cy < CANVAS_H) {
                     if (last_tx >= 0) {
                         int steps = std::max(abs(cx - last_tx), abs(cy - last_ty)) + 1;
                         for (int s = 0; s <= steps; s++) {
                             int ix = last_tx + (cx - last_tx) * s / steps;
                             int iy = last_ty + (cy - last_ty) * s / steps;
                             paint_brush(canvas, ix, iy, brush_radius, paint_val);
                         }
                     }
                     else {
                         paint_brush(canvas, cx, cy, brush_radius, paint_val);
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
                 std::string payload = "{\"title_id\":\"" + active_comm.title_id + "\",\"author_id\":\"" + escape_json(device_id) + "\",\"username\":\"" + escape_json(username) + "\",\"avatar_b64\":\"" + escape_json(active_avatar_b64) + "\",\"content\":\"\",\"drawing\":\"" + canvas + "\"}";
                 http_post_json(BASE_URL + "/posts", payload);
                 following_feed = false;
                 posts = fetch_posts(active_comm.title_id, device_id, false);
                 post_idx = 0;
                 mode = MODE_FEED;
             }
             SDL_SetRenderDrawColor(ren, 235, 238, 242, 255);
             SDL_RenderClear(ren);
             draw_text(ren, font, "Draw on the Touchscreen!", 480, 28, dark);
             draw_button(ren, small_font, btn_s, "Small", brush_radius == 0 ? theme_red : white, brush_radius == 0 ? white : dark);
             draw_button(ren, small_font, btn_m, "Medium", brush_radius == 1 ? theme_red : white, brush_radius == 1 ? white : dark);
             draw_button(ren, small_font, btn_lg, "Large", brush_radius == 2 ? theme_red : white, brush_radius == 2 ? white : dark);
             draw_button(ren, small_font, btn_pen, "[R] Pen", !eraser_mode ? theme_red : white, !eraser_mode ? white : dark);
             draw_button(ren, small_font, btn_eras, "[R] Eraser", eraser_mode ? blue : white, eraser_mode ? white : dark);
             SDL_Rect pad_bg = { box_x, box_y, CANVAS_W * scale, CANVAS_H * scale };
             SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
             SDL_RenderFillRect(ren, &pad_bg);
             draw_miiverse_art(ren, canvas, box_x, box_y, scale);
             draw_button(ren, small_font, btn_submit, "[A] Post Drawing", white, theme_red);
             draw_button(ren, small_font, btn_clear, "[L] Clear Canvas", white, dark);
             draw_button(ren, small_font, btn_cancel, "[B] Cancel", white, dark_red);
             }
             SDL_RenderPresent(ren); }
             cleanup_avatar_cache();
             if (font) TTF_CloseFont(font);
             if (small_font) TTF_CloseFont(small_font);
             IMG_Quit();
             TTF_Quit();
             SDL_DestroyRenderer(ren);
             SDL_DestroyWindow(win);
             SDL_Quit(); }