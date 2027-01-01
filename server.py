import os
import time
import sqlite3
from typing import Optional
from fastapi import FastAPI, HTTPException, Header
from pydantic import BaseModel

app = FastAPI()
DB_FILE = os.getenv("DB_PATH", "nxverse.db")
ADMIN_KEY = os.getenv("ADMIN_KEY", "CHANGE_THIS_SECRET_KEY")

# Edit this list to open, rename, or remove communities on server restart
COMMUNITIES = [
    ("0000000000000000", "General Switch Plaza"),
    ("01007EF00011E000", "The Legend of Zelda: Breath of the Wild"),
    ("0100000000010000", "Super Mario Odyssey"),
    ("01006A800016E000", "Super Smash Bros. Ultimate"),
    ("0100F8F0000A2000", "Splatoon 3"),
    ("0100152000022000", "Mario Kart 8 Deluxe"),
    ("01006F8002326000", "Animal Crossing: New Horizons"),
]

# Simple in-memory rate limiter (device_id -> last_post_timestamp)
last_post_time = {}

def get_db():
    conn = sqlite3.connect(DB_FILE)
    conn.row_factory = sqlite3.Row
    return conn

with get_db() as conn:
    conn.execute("""
        CREATE TABLE IF NOT EXISTS communities (
            title_id TEXT PRIMARY KEY,
            name TEXT NOT NULL
        )
    """)
    conn.execute("""
        CREATE TABLE IF NOT EXISTS posts (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            title_id TEXT NOT NULL,
            author_id TEXT NOT NULL DEFAULT '',
            username TEXT NOT NULL,
            content TEXT DEFAULT '',
            drawing TEXT DEFAULT '',
            yeahs INTEGER DEFAULT 0
        )
    """)
    conn.execute("""
        CREATE TABLE IF NOT EXISTS comments (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            post_id INTEGER NOT NULL,
            parent_id INTEGER DEFAULT 0,
            author_id TEXT NOT NULL DEFAULT '',
            username TEXT NOT NULL,
            content TEXT NOT NULL
        )
    """)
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
    conn.executemany("INSERT INTO communities (title_id, name) VALUES (?, ?)", COMMUNITIES)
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

class PostCreate(BaseModel):
    title_id: str
    author_id: str
    username: str
    content: Optional[str] = ""
    drawing: Optional[str] = ""

class CommentCreate(BaseModel):
    parent_id: int = 0
    author_id: str
    username: str
    content: str

class DeviceAction(BaseModel):
    device_id: str

class FollowRequest(BaseModel):
    follower_id: str
    target_id: str

@app.get("/")
def health():
    return {"status": "NX-Verse Online"}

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
            c_count = conn.execute("SELECT COUNT(*) FROM comments WHERE post_id = ?", (item["id"],)).fetchone()[0]
            item["yeahed"] = 1 if liked else 0
            item["following"] = 1 if followed else 0
            item["comment_count"] = c_count
            results.append(item)
        return results

@app.post("/posts")
def create_post(post: PostCreate):
    check_moderation(post.author_id, check_cooldown=True)
    clean_user = (post.username.strip() or "SwitchUser")[:24]
    clean_text = (post.content or "").strip()[:280]
    clean_art = post.drawing if (post.drawing and len(post.drawing) == 38400 and set(post.drawing) <= {"0", "1"}) else ""

    if not clean_text and not clean_art:
        raise HTTPException(status_code=400, detail="Empty post")

    with get_db() as conn:
        cur = conn.execute(
            "INSERT INTO posts (title_id, author_id, username, content, drawing) VALUES (?, ?, ?, ?, ?)",
            (post.title_id, post.author_id, clean_user, clean_text, clean_art)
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

@app.get("/posts/{post_id}/comments")
def get_comments(post_id: int):
    with get_db() as conn:
        rows = conn.execute(
            "SELECT * FROM comments WHERE post_id = ? ORDER BY id ASC",
            (post_id,)
        ).fetchall()
        all_c = [dict(r) for r in rows]

        ordered = []
        def add_children(parent_id, depth):
            for c in all_c:
                if c["parent_id"] == parent_id:
                    c["depth"] = depth
                    ordered.append(c)
                    add_children(c["id"], depth + 1)

        add_children(0, 0)
        return ordered

@app.post("/posts/{post_id}/comments")
def add_comment(post_id: int, comment: CommentCreate):
    check_moderation(comment.author_id, check_cooldown=True)
    clean_user = (comment.username.strip() or "SwitchUser")[:24]
    clean_text = comment.content.strip()[:280]
    if not clean_text:
        raise HTTPException(status_code=400, detail="Empty comment")

    with get_db() as conn:
        cur = conn.execute(
            "INSERT INTO comments (post_id, parent_id, author_id, username, content) VALUES (?, ?, ?, ?, ?)",
            (post_id, comment.parent_id, comment.author_id, clean_user, clean_text)
        )
        conn.commit()
        return {"id": cur.lastrowid}

# --- ADMIN MODERATION ENDPOINTS ---
@app.delete("/admin/posts/{post_id}")
def delete_post(post_id: int, x_admin_key: str = Header("")):
    if x_admin_key != ADMIN_KEY:
        raise HTTPException(status_code=401, detail="Invalid admin key")
    with get_db() as conn:
        conn.execute("DELETE FROM posts WHERE id = ?", (post_id,))
        conn.execute("DELETE FROM comments WHERE post_id = ?", (post_id,))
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
