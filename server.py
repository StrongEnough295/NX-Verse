import os
import time
import sqlite3
from typing import Optional
from fastapi import FastAPI, HTTPException, Header
from pydantic import BaseModel

app = FastAPI()
DB_FILE = os.getenv("DB_PATH", "nxverse.db")
ADMIN_KEY = os.getenv("ADMIN_KEY", "CHANGE_THIS_SECRET_KEY")

COMMUNITIES = [
    ("0000000000000000", "General Switch Plaza", "NSW", "E60012"),
    ("01007EF00011E000", "The Legend of Zelda: Breath of the Wild", "BOTW", "1E824C"),
    ("0100000000010000", "Super Mario Odyssey", "SMO", "D91E18"),
    ("01006A800016E000", "Super Smash Bros. Ultimate", "SSBU", "2C3E50"),
    ("0100F8F0000A2000", "Splatoon 3", "SPL3", "663399"),
    ("0100152000022000", "Mario Kart 8 Deluxe", "MK8D", "0066CC"),
    ("01006F8002326000", "Animal Crossing: New Horizons", "ACNH", "2ECC71"),
]

last_post_time = {}

def get_db():
    conn = sqlite3.connect(DB_FILE)
    conn.row_factory = sqlite3.Row
    return conn

with get_db() as conn:
    conn.execute("""
        CREATE TABLE IF NOT EXISTS communities (
            title_id TEXT PRIMARY KEY,
            name TEXT NOT NULL,
            icon TEXT NOT NULL DEFAULT 'NSW',
            banner TEXT NOT NULL DEFAULT 'E60012'
        )
    """)
    comm_cols = [row["name"] for row in conn.execute("PRAGMA table_info(communities)").fetchall()]
    if "icon" not in comm_cols:
        conn.execute("ALTER TABLE communities ADD COLUMN icon TEXT NOT NULL DEFAULT 'NSW'")
    if "banner" not in comm_cols:
        conn.execute("ALTER TABLE communities ADD COLUMN banner TEXT NOT NULL DEFAULT 'E60012'")

    conn.execute("""
        CREATE TABLE IF NOT EXISTS users (
            device_id TEXT PRIMARY KEY,
            username TEXT NOT NULL,
            username_lower TEXT UNIQUE NOT NULL,
            avatar_b64 TEXT NOT NULL DEFAULT ''
        )
    """)
    user_cols = [row["name"] for row in conn.execute("PRAGMA table_info(users)").fetchall()]
    if "avatar_b64" not in user_cols:
        conn.execute("ALTER TABLE users ADD COLUMN avatar_b64 TEXT NOT NULL DEFAULT ''")

    conn.execute("""
        CREATE TABLE IF NOT EXISTS posts (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            title_id TEXT NOT NULL,
            author_id TEXT NOT NULL DEFAULT '',
            username TEXT NOT NULL,
            avatar_b64 TEXT NOT NULL DEFAULT '',
            content TEXT DEFAULT '',
            drawing TEXT DEFAULT '',
            yeahs INTEGER DEFAULT 0
        )
    """)
    post_cols = [row["name"] for row in conn.execute("PRAGMA table_info(posts)").fetchall()]
    if "avatar_b64" not in post_cols:
        conn.execute("ALTER TABLE posts ADD COLUMN avatar_b64 TEXT NOT NULL DEFAULT ''")

    conn.execute("""
        CREATE TABLE IF NOT EXISTS yeahs_log (
            post_id INTEGER NOT NULL,
            device_id TEXT NOT NULL,
            PRIMARY KEY (post_id, device_id)
        )
    """)
    conn.execute("""
        CREATE TABLE IF NOT EXISTS follows (
            follower_id TEXT NOT NULL,
            target_id TEXT NOT NULL,
            PRIMARY KEY (follower_id, target_id)
        )
    """)
    conn.execute("""
        CREATE TABLE IF NOT EXISTS community_follows (
            device_id TEXT NOT NULL,
            title_id TEXT NOT NULL,
            PRIMARY KEY (device_id, title_id)
        )
    """)
    conn.execute("""
        CREATE TABLE IF NOT EXISTS banned_devices (
            device_id TEXT PRIMARY KEY
        )
    """)

    conn.execute("DELETE FROM communities")
    conn.executemany(
        "INSERT INTO communities (title_id, name, icon, banner) VALUES (?, ?, ?, ?)",
        COMMUNITIES
    )
    conn.commit()

def check_moderation(device_id: str, check_cooldown: bool = False):
    with get_db() as conn:
        banned = conn.execute("SELECT 1 FROM banned_devices WHERE device_id = ?", (device_id,)).fetchone()
        if banned:
            raise HTTPException(status_code=403, detail="Device banned")
    if check_cooldown:
        now = time.time()
        if now - last_post_time.get(device_id, 0) < 15:
            raise HTTPException(status_code=429, detail="Please wait 15 seconds between posts")
        last_post_time[device_id] = now

class ProfileUpdate(BaseModel):
    device_id: str
    username: str
    avatar_b64: str = ""

class PostCreate(BaseModel):
    title_id: str
    author_id: str
    username: str
    avatar_b64: str = ""
    content: Optional[str] = ""
    drawing: Optional[str] = ""

class DeviceAction(BaseModel):
    device_id: str

class FollowRequest(BaseModel):
    follower_id: str
    target_id: str

@app.get("/")
def health():
    return {"status": "NX-Verse Online"}

@app.post("/profile")
def update_profile(prof: ProfileUpdate):
    check_moderation(prof.device_id)
    clean_name = prof.username.strip()[:20]
    if not clean_name:
        return {"ok": 0, "error": "Name cannot be empty"}
    lower_name = clean_name.lower()
    clean_av = (prof.avatar_b64 or "").strip()[:180000]

    with get_db() as conn:
        owner = conn.execute(
            "SELECT device_id FROM users WHERE username_lower = ?",
            (lower_name,)
        ).fetchone()

        if owner and owner["device_id"] != prof.device_id:
            return {"ok": 0, "error": "Name already taken!"}

        conn.execute("""
            INSERT INTO users (device_id, username, username_lower, avatar_b64)
            VALUES (?, ?, ?, ?)
            ON CONFLICT(device_id) DO UPDATE SET
                username = excluded.username,
                username_lower = excluded.username_lower,
                avatar_b64 = CASE WHEN excluded.avatar_b64 != '' THEN excluded.avatar_b64 ELSE users.avatar_b64 END
        """, (prof.device_id, clean_name, lower_name, clean_av))

        if clean_av:
            conn.execute(
                "UPDATE posts SET username = ?, avatar_b64 = ? WHERE author_id = ?",
                (clean_name, clean_av, prof.device_id)
            )
        else:
            conn.execute(
                "UPDATE posts SET username = ? WHERE author_id = ?",
                (clean_name, prof.device_id)
            )
        conn.commit()
        return {"ok": 1, "username": clean_name}

@app.get("/communities")
def list_communities(device_id: str = ""):
    with get_db() as conn:
        rows = conn.execute("SELECT * FROM communities ORDER BY name ASC").fetchall()
        results = []
        for r in rows:
            item = dict(r)
            fav = conn.execute(
                "SELECT 1 FROM community_follows WHERE device_id = ? AND title_id = ?",
                (device_id, item["title_id"])
            ).fetchone()
            item["followed"] = 1 if fav else 0
            results.append(item)
        results.sort(key=lambda x: (-x["followed"], x["name"]))
        return results

@app.post("/communities/{title_id}/follow")
def toggle_community_follow(title_id: str, req: DeviceAction):
    with get_db() as conn:
        exists = conn.execute(
            "SELECT 1 FROM community_follows WHERE device_id = ? AND title_id = ?",
            (req.device_id, title_id)
        ).fetchone()
        if exists:
            conn.execute("DELETE FROM community_follows WHERE device_id = ? AND title_id = ?", (req.device_id, title_id))
            followed = 0
        else:
            conn.execute("INSERT INTO community_follows (device_id, title_id) VALUES (?, ?)", (req.device_id, title_id))
            followed = 1
        conn.commit()
        return {"followed": followed}

@app.get("/posts")
def get_posts(title_id: Optional[str] = None, feed_for: Optional[str] = None, device_id: str = ""):
    with get_db() as conn:
        if feed_for:
            rows = conn.execute("""
                SELECT p.* FROM posts p
                JOIN follows f ON p.author_id = f.target_id
                WHERE f.follower_id = ?
                ORDER BY p.id DESC LIMIT 30
            """, (feed_for,)).fetchall()
        elif title_id:
            rows = conn.execute(
                "SELECT * FROM posts WHERE title_id = ? ORDER BY id DESC LIMIT 30",
                (title_id,)
            ).fetchall()
        else:
            rows = conn.execute("SELECT * FROM posts ORDER BY id DESC LIMIT 30").fetchall()

        results = []
        for r in rows:
            item = dict(r)
            liked = conn.execute(
                "SELECT 1 FROM yeahs_log WHERE post_id = ? AND device_id = ?",
                (item["id"], device_id)
            ).fetchone()
            followed = conn.execute(
                "SELECT 1 FROM follows WHERE follower_id = ? AND target_id = ?",
                (device_id, item["author_id"])
            ).fetchone()
            item["yeahed"] = 1 if liked else 0
            item["following"] = 1 if followed else 0
            results.append(item)
        return results

@app.post("/posts")
def create_post(post: PostCreate):
    check_moderation(post.author_id, check_cooldown=True)
    clean_text = (post.content or "").strip()[:280]
    clean_art = post.drawing if (post.drawing and len(post.drawing) == 38400 and set(post.drawing) <= {"0", "1"}) else ""

    if not clean_text and not clean_art:
        raise HTTPException(status_code=400, detail="Empty post")

    with get_db() as conn:
        user_row = conn.execute(
            "SELECT username, avatar_b64 FROM users WHERE device_id = ?",
            (post.author_id,)
        ).fetchone()

        if user_row:
            final_name = user_row["username"]
            final_av = user_row["avatar_b64"] or (post.avatar_b64 or "").strip()[:180000]
        else:
            candidate = (post.username.strip() or "SwitchUser")[:20]
            taken = conn.execute(
                "SELECT 1 FROM users WHERE username_lower = ?",
                (candidate.lower(),)
            ).fetchone()
            if taken:
                candidate = f"Player_{post.author_id[-4:]}"
            final_name = candidate
            final_av = (post.avatar_b64 or "").strip()[:180000]

        cur = conn.execute(
            "INSERT INTO posts (title_id, author_id, username, avatar_b64, content, drawing) VALUES (?, ?, ?, ?, ?, ?)",
            (post.title_id, post.author_id, final_name, final_av, clean_text, clean_art)
        )
        conn.commit()
        return {"id": cur.lastrowid}

@app.post("/posts/{post_id}/yeah")
def toggle_yeah(post_id: int, req: DeviceAction):
    check_moderation(req.device_id)
    with get_db() as conn:
        exists = conn.execute(
            "SELECT 1 FROM yeahs_log WHERE post_id = ? AND device_id = ?",
            (post_id, req.device_id)
        ).fetchone()
        if exists:
            conn.execute("DELETE FROM yeahs_log WHERE post_id = ? AND device_id = ?", (post_id, req.device_id))
            conn.execute("UPDATE posts SET yeahs = MAX(0, yeahs - 1) WHERE id = ?", (post_id,))
            yeahed = 0
        else:
            conn.execute("INSERT INTO yeahs_log (post_id, device_id) VALUES (?, ?)", (post_id, req.device_id))
            conn.execute("UPDATE posts SET yeahs = yeahs + 1 WHERE id = ?", (post_id,))
            yeahed = 1
        conn.commit()
        row = conn.execute("SELECT yeahs FROM posts WHERE id = ?", (post_id,)).fetchone()
        return {"yeahs": row["yeahs"] if row else 0, "yeahed": yeahed}

@app.post("/follow")
def toggle_follow(req: FollowRequest):
    if req.follower_id == req.target_id:
        return {"following": 0}
    with get_db() as conn:
        exists = conn.execute(
            "SELECT 1 FROM follows WHERE follower_id = ? AND target_id = ?",
            (req.follower_id, req.target_id)
        ).fetchone()
        if exists:
            conn.execute("DELETE FROM follows WHERE follower_id = ? AND target_id = ?", (req.follower_id, req.target_id))
            following = 0
        else:
            conn.execute("INSERT INTO follows (follower_id, target_id) VALUES (?, ?)", (req.follower_id, req.target_id))
            following = 1
        conn.commit()
        return {"following": following}

@app.delete("/admin/posts/{post_id}")
def delete_post(post_id: int, x_admin_key: str = Header("")):
    if x_admin_key != ADMIN_KEY:
        raise HTTPException(status_code=401, detail="Invalid admin key")
    with get_db() as conn:
        conn.execute("DELETE FROM posts WHERE id = ?", (post_id,))
        conn.commit()
        return {"deleted_post": post_id}

@app.post("/admin/ban/{device_id}")
def ban_device(device_id: str, x_admin_key: str = Header("")):
    if x_admin_key != ADMIN_KEY:
        raise HTTPException(status_code=401, detail="Invalid admin key")
    with get_db() as conn:
        conn.execute("INSERT OR IGNORE INTO banned_devices (device_id) VALUES (?)", (device_id,))
        conn.commit()
        return {"banned": device_id}
