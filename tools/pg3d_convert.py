#!/usr/bin/env python3
"""Converts original Pixel Gun 3D v2.7 Unity YAML/PNG/WAV/MP3 assets (upstream/PG3D-2.7/Assets/)
into compact, big-endian Xbox 360-native binary packs in build/data/.

Outputs:
  build/data/manifest.bin   - Level/weapon/enemy/audio/UI directory & exact original stats
  build/data/audio.bin      - All original .wav SFX + .mp3 music tracks (11,025 Hz mono s16 BE PCM)
  build/data/ui.bin         - Original PG3D-2.7 UI/loading/menu/HUD/weapon-preview textures (ARGB BE)
  build/data/weapons.bin    - All 6 original weapons (exact WeaponSounds stats + 3D meshes + textures)
  build/data/enemies.bin    - All 7 original enemy types (exact Sounds stats + 3D meshes + level skins)
  build/data/level_0.bin..6 - All 7 original campaign scenes (+ bonus level_7.bin = Level2.unity)

Zero external proprietary assets are committed to git; users run this locally against their own PG3D-2.7 copy.
"""
import math
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
ASSETS = ROOT / "upstream" / "PG3D-2.7" / "Assets"
OUT = ROOT / "build" / "data"

# Exact Switcher.cs campaign order (PG3D 2.7)
LEVEL_DEFS = [
    ("Level1_cementery.unity", "CEMETERY",   "level1_background.mp3", "Level_1_Loading.png", 1),
    ("Level2_maze.unity",      "MAZE",       "level2_background.mp3", "Level_2_Load.png",    2),
    ("Level3_city.unity",      "CITY",       "level3_background.mp3", "Level_3_Load.png",    3),
    ("level4.unity",           "FOREST",     "level4_background.mp3", "level4.png",          4),
    ("level6.unity",           "HOSPITAL",   "level5_background.mp3", "level5.png",          5),
    ("level1_prison.unity",    "PRISON",     "level6_background.mp3", "Level_6_Load.png",    6),
    ("Level_Area51.unity",     "AREA 51",    "level7_background.mp3", "Level_7_Load.png",    7),
    ("Level2.unity",           "FARM",       "level1_background.mp3", "Level_1_Loading.png", 1),
]

ENEMY_FILES = [
    "Zomb1.prefab",
    "Enemy2_go.prefab",
    "Enemy3.prefab",
    "Enemy4_go.prefab",
    "Enemy6_go.prefab",
    "Enemy7_go.prefab",
    "Enemy8_go.prefab",
]

WEAPON_FILES = [
    "Weapon1.prefab",
    "Weapon2.prefab",
    "Weapon3.prefab",
    "Weapon4.prefab",
    "Weapon5.prefab",
    "Weapon6.prefab",
]

UI_TEXTURES = [
    ("splash",      "Texture2D/Splash_Android.png",        512, 256),
    ("best_score",  "Texture2D/best_score.png",            256,  64),
    ("start_btn",   "Texture2D/start.png",                 256, 128),
    ("gameover",    "Texture2D/GameOver_Fon.png",          512, 256),
    ("pause_bg",    "Texture2D/Pause_Fon.png",             512, 256),
    ("pause_title", "Texture2D/pause_title.png",           256,  64),
    ("heart",       "Texture2D/heart.png",                  64,  64),
    ("ammo_icon",   "Texture2D/ammo_icon.png",              64,  64),
    ("score_base",  "Texture2D/score_base.png",            128,  64),
    ("aim",         "Texture2D/aim.png",                    64,  64),
    ("blood",       "Texture2D/Blood.png",                 256, 256),
    ("load_1",      "Resources/Level_1_Loading.png",       512, 256),
    ("load_2",      "Texture2D/Level_2_Load.png",          512, 256),
    ("load_3",      "Texture2D/Level_3_Load.png",          512, 256),
    ("load_4",      "Texture2D/level4.png",                512, 256),
    ("load_5",      "Texture2D/level5.png",                512, 256),
    ("load_6",      "Texture2D/Level_6_Load.png",          512, 256),
    ("load_7",      "Texture2D/Level_7_Load.png",          512, 256),
    ("next_loop",   "Resources/NextLoopFon.png",           512, 256),
    ("wpn_1",       "Texture2D/pixlgun.png",               128,  64),
    ("wpn_2",       "Texture2D/remington870.png",          128,  64),
    ("wpn_3",       "Texture2D/uzi.png",                   128,  64),
    ("wpn_4",       "Texture2D/colt45.png",                128,  64),
    ("wpn_5",       "Texture2D/m249.png",                  128,  64),
    ("wpn_6",       "Texture2D/pick_0.png",                128,  64),
]

# ---------- Math (Unity LH Y-up column-major 4x4) ----------

def mat_id():
    return [1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1]

def mat_mul(a, b):
    r = [0.0] * 16
    for c in range(4):
        for row in range(4):
            r[c*4 + row] = sum(a[k*4 + row] * b[c*4 + k] for k in range(4))
    return r

def mat_trs(pos, rot, scale):
    qx, qy, qz, qw = rot
    n = math.sqrt(qx*qx + qy*qy + qz*qz + qw*qw)
    if n > 1e-8:
        qx, qy, qz, qw = qx/n, qy/n, qz/n, qw/n
    else:
        qx, qy, qz, qw = 0.0, 0.0, 0.0, 1.0
    xx, yy, zz = qx*qx, qy*qy, qz*qz
    xy, xz, yz = qx*qy, qx*qz, qy*qz
    wx, wy, wz = qw*qx, qw*qy, qw*qz
    sx, sy, sz = scale
    return [
        (1 - 2*(yy + zz)) * sx, (2*(xy + wz)) * sx,       (2*(xz - wy)) * sx,       0.0,
        (2*(xy - wz)) * sy,     (1 - 2*(xx + zz)) * sy,   (2*(yz + wx)) * sy,       0.0,
        (2*(xz + wy)) * sz,     (2*(yz - wx)) * sz,       (1 - 2*(xx + yy)) * sz,   0.0,
        pos[0],                 pos[1],                   pos[2],                   1.0,
    ]

def xform_pt(m, p):
    x, y, z = p
    return (
        m[0]*x + m[4]*y + m[8]*z  + m[12],
        m[1]*x + m[5]*y + m[9]*z  + m[13],
        m[2]*x + m[6]*y + m[10]*z + m[14],
    )

def xform_dir(m, d):
    x, y, z = d
    vx = m[0]*x + m[4]*y + m[8]*z
    vy = m[1]*x + m[5]*y + m[9]*z
    vz = m[2]*x + m[6]*y + m[10]*z
    ln = math.sqrt(vx*vx + vy*vy + vz*vz)
    if ln > 1e-6:
        return (vx/ln, vy/ln, vz/ln)
    return (0.0, 1.0, 0.0)

def parse_vec3(s, default=(0.0, 0.0, 0.0)):
    if not s:
        return default
    mx = re.search(r"x:\s*([-+0-9.eE]+)", s)
    my = re.search(r"y:\s*([-+0-9.eE]+)", s)
    mz = re.search(r"z:\s*([-+0-9.eE]+)", s)
    if not (mx and my and mz):
        return default
    return (float(mx.group(1)), float(my.group(1)), float(mz.group(1)))

def parse_vec4(s, default=(0.0, 0.0, 0.0, 1.0)):
    if not s:
        return default
    mx = re.search(r"x:\s*([-+0-9.eE]+)", s)
    my = re.search(r"y:\s*([-+0-9.eE]+)", s)
    mz = re.search(r"z:\s*([-+0-9.eE]+)", s)
    mw = re.search(r"w:\s*([-+0-9.eE]+)", s)
    if not (mx and my and mz and mw):
        return default
    return (float(mx.group(1)), float(my.group(1)), float(mz.group(1)), float(mw.group(1)))

def parse_color(s, default=(1.0, 1.0, 1.0, 1.0)):
    if not s:
        return default
    mr = re.search(r"r:\s*([-+0-9.eE]+)", s)
    mg = re.search(r"g:\s*([-+0-9.eE]+)", s)
    mb = re.search(r"b:\s*([-+0-9.eE]+)", s)
    ma = re.search(r"a:\s*([-+0-9.eE]+)", s)
    if not (mr and mg and mb):
        return default
    return (float(mr.group(1)), float(mg.group(1)), float(mb.group(1)), float(ma.group(1)) if ma else 1.0)

def split_unity_docs(text):
    """Fast regex splitter for Unity YAML 1.1 documents: returns list of (class_id, file_id, body)."""
    docs = []
    parts = re.split(r"^--- !u!(\d+) &(\d+)\s*\n", text, flags=re.M)
    for i in range(1, len(parts), 3):
        docs.append((int(parts[i]), int(parts[i+1]), parts[i+2]))
    return docs

# ---------- GUID & Cache Helpers ----------

def index_guids():
    gmap = {}
    for dp, _, fns in os.walk(ASSETS):
        for fn in fns:
            if not fn.endswith(".meta"):
                continue
            p = os.path.join(dp, fn)
            with open(p, "r", errors="replace") as f:
                head = f.read(220)
            m = re.search(r"guid:\s*([0-9a-f]{32})", head)
            if m:
                gmap[m.group(1)] = Path(p[:-5])
    return gmap

def nearest_pow2(n, lo=16, hi=256):
    p = lo
    while p * 2 <= n and p * 2 <= hi:
        p *= 2
    return p

def load_texture_argb(path: Path, max_w=256, max_h=256, force_size=None):
    """Loads PNG into big-endian 0xAARRGGBB uint32 pixels (top-to-bottom)."""
    if path is None or not path.is_file():
        return 4, 4, struct.pack(">16I", *([0xFFFFFFFF] * 16))
    im = Image.open(path).convert("RGBA")
    if force_size is not None:
        tw, th = force_size
    else:
        w, h = im.size
        tw = nearest_pow2(w, 16, max_w)
        th = nearest_pow2(h, 16, max_h)
        if w > tw or h > th:
            im = im.resize((tw, th), Image.Resampling.BILINEAR)
        else:
            tw, th = w, h
            # Ensure POT dimensions for Xenos tiled textures
            pw = nearest_pow2(w, 16, max_w)
            ph = nearest_pow2(h, 16, max_h)
            if pw != w or ph != h:
                tw, th = pw, ph
    if im.size != (tw, th):
        im = im.resize((tw, th), Image.Resampling.BILINEAR)
    raw = im.tobytes() # R,G,B,A bytes
    # Convert to big-endian 0xAARRGGBB (exact format xsdk_texture_upload expects on PPC)
    out = bytearray(tw * th * 4)
    for i in range(0, len(raw), 4):
        r, g, b, a = raw[i], raw[i+1], raw[i+2], raw[i+3]
        out[i]   = a
        out[i+1] = r
        out[i+2] = g
        out[i+3] = b
    return tw, th, bytes(out)

# ---------- Unity Material & Mesh Parsers ----------

_mat_cache = {}
def parse_material(mat_path: Path, gmap):
    if mat_path in _mat_cache:
        return _mat_cache[mat_path]
    res = {"tex": None, "color": (1.0, 1.0, 1.0, 1.0), "uv_scale": (1.0, 1.0), "uv_offset": (0.0, 0.0), "name": mat_path.stem if mat_path else "default"}
    if mat_path and mat_path.is_file():
        t = mat_path.read_text(errors="replace")
        mt = re.search(r"name:\s*_MainTex\s*\n\s*second:\s*\n\s*m_Texture:\s*\{[^\}]*guid:\s*([0-9a-f]{32})[^\}]*\}\s*\n\s*m_Scale:\s*\{([^}]+)\}\s*\n\s*m_Offset:\s*\{([^}]+)\}", t)
        if mt:
            g = mt.group(1)
            if g in gmap and gmap[g].suffix.lower() in (".png", ".jpg", ".tga", ".bmp"):
                res["tex"] = gmap[g]
            sc = re.search(r"x:\s*([-+0-9.eE]+).*?y:\s*([-+0-9.eE]+)", mt.group(2))
            of = re.search(r"x:\s*([-+0-9.eE]+).*?y:\s*([-+0-9.eE]+)", mt.group(3))
            if sc: res["uv_scale"] = (float(sc.group(1)), float(sc.group(2)))
            if of: res["uv_offset"] = (float(of.group(1)), float(of.group(2)))
        mc = re.search(r"name:\s*_Color\s*\n\s*second:\s*\{([^}]+)\}", t)
        if mc:
            res["color"] = parse_color(mc.group(1))
    _mat_cache[mat_path] = res
    return res

def builtin_cube_mesh():
    faces = [
        (( 1,0,0), [(.5,-.5,.5),(.5,-.5,-.5),(.5,.5,-.5),(.5,.5,.5)]),
        ((-1,0,0), [(-.5,-.5,-.5),(-.5,-.5,.5),(-.5,.5,.5),(-.5,.5,-.5)]),
        ((0, 1,0), [(-.5,.5,.5),(.5,.5,.5),(.5,.5,-.5),(-.5,.5,-.5)]),
        ((0,-1,0), [(-.5,-.5,-.5),(.5,-.5,-.5),(.5,-.5,.5),(-.5,-.5,.5)]),
        ((0,0, 1), [(-.5,-.5,.5),(.5,-.5,.5),(.5,.5,.5),(-.5,.5,.5)]),
        ((0,0,-1), [(.5,-.5,-.5),(-.5,-.5,-.5),(-.5,.5,-.5),(.5,.5,-.5)]),
    ]
    verts = []
    inds = []
    for n, cs in faces:
        bi = len(verts)
        uvs = [(0,0),(1,0),(1,1),(0,1)]
        for c, uv in zip(cs, uvs):
            verts.append((c[0], c[1], c[2], n[0], n[1], n[2], uv[0], uv[1]))
        inds.extend([bi, bi+1, bi+2, bi, bi+2, bi+3])
    return {"verts": verts, "submeshes": [inds]}

def builtin_plane_mesh(size=10.0):
    h = size * 0.5
    verts = [
        (-h, 0, -h, 0, 1, 0, 0, 0),
        (-h, 0,  h, 0, 1, 0, 0, 1),
        ( h, 0,  h, 0, 1, 0, 1, 1),
        ( h, 0, -h, 0, 1, 0, 1, 0),
    ]
    return {"verts": verts, "submeshes": [[0, 1, 2, 0, 2, 3]]}

def unpack_pbv_ints(section_txt, field_name):
    m = re.search(rf"    {field_name}:\s*\n\s*m_NumItems:\s*(\d+)\s*\n\s*m_Data:\s*([0-9a-fA-F]*)\s*\n\s*m_BitSize:\s*(\d+)", section_txt)
    if not m:
        return []
    count, hex_data, bit_size = int(m.group(1)), m.group(2), int(m.group(3))
    if count == 0 or bit_size == 0 or not hex_data:
        return []
    data = bytes.fromhex(hex_data)
    out = []
    bit_pos = 0
    for _ in range(count):
        val = 0
        bits_read = 0
        while bits_read < bit_size:
            byte_idx = bit_pos >> 3
            if byte_idx >= len(data):
                break
            bit_off = bit_pos & 7
            take = min(bit_size - bits_read, 8 - bit_off)
            mask = (1 << take) - 1
            val |= ((data[byte_idx] >> bit_off) & mask) << bits_read
            bit_pos += take
            bits_read += take
        out.append(val)
    return out

def unpack_pbv_floats(section_txt, field_name):
    m = re.search(
        rf"    {field_name}:\s*\n\s*m_NumItems:\s*(\d+)\s*\n\s*m_Range:\s*([-+0-9.eE]+)\s*\n\s*m_Start:\s*([-+0-9.eE]+)\s*\n\s*m_Data:\s*([0-9a-fA-F]*)\s*\n\s*m_BitSize:\s*(\d+)",
        section_txt,
    )
    if not m:
        return []
    count, rng, start, hex_data, bit_size = int(m.group(1)), float(m.group(2)), float(m.group(3)), m.group(4), int(m.group(5))
    if count == 0 or bit_size == 0 or not hex_data:
        return []
    data = bytes.fromhex(hex_data)
    scale = rng / float((1 << bit_size) - 1)
    out = []
    bit_pos = 0
    for _ in range(count):
        val = 0
        bits_read = 0
        while bits_read < bit_size:
            byte_idx = bit_pos >> 3
            if byte_idx >= len(data):
                break
            bit_off = bit_pos & 7
            take = min(bit_size - bits_read, 8 - bit_off)
            mask = (1 << take) - 1
            val |= ((data[byte_idx] >> bit_off) & mask) << bits_read
            bit_pos += take
            bits_read += take
        out.append(start + val * scale)
    return out

def decode_compressed_mesh(t):
    cm_pos = t.find("m_CompressedMesh:")
    if cm_pos < 0:
        return None
    sec = t[cm_pos:]
    vf = unpack_pbv_floats(sec, "m_Vertices")
    if not vf:
        return None
    vc = len(vf) // 3
    uvf = unpack_pbv_floats(sec, "m_UV")
    nf = unpack_pbv_floats(sec, "m_Normals")
    ns = unpack_pbv_ints(sec, "m_NormalSigns")
    all_idx = unpack_pbv_ints(sec, "m_Triangles")
    if not all_idx:
        return None

    verts = []
    for vi in range(vc):
        px, py, pz = vf[vi*3], vf[vi*3+1], vf[vi*3+2]
        if len(nf) >= (vi+1)*2:
            nx, ny = nf[vi*2], nf[vi*2+1]
            nz_sq = max(0.0, 1.0 - nx*nx - ny*ny)
            sgn = 1.0 if (vi < len(ns) and ns[vi] != 0) else -1.0
            nz = math.sqrt(nz_sq) * sgn
        else:
            nx, ny, nz = 0.0, 1.0, 0.0
        if len(uvf) >= (vi+1)*2:
            u, v = uvf[vi*2], uvf[vi*2+1]
        else:
            u, v = 0.0, 0.0
        verts.append((px, py, pz, nx, ny, nz, u, v))

    submeshes = []
    for sm in re.finditer(r"firstByte:\s*(\d+)\s*\n\s*indexCount:\s*(\d+)\s*\n\s*topology:\s*(\d+)", t):
        fb = int(sm.group(1)) // 2
        ic = int(sm.group(2))
        topo = int(sm.group(3))
        if topo == 0 and ic >= 3 and fb + ic <= len(all_idx):
            submeshes.append(all_idx[fb:fb+ic])
    if not submeshes:
        submeshes.append(all_idx)
    return {"verts": verts, "submeshes": submeshes}

_mesh_cache = {}
def parse_mesh(mesh_path: Path, file_id: int = 0):
    if mesh_path is None:
        if file_id in (10202,): return builtin_cube_mesh()
        if file_id in (10209,): return builtin_plane_mesh(10.0)
        if file_id in (10210,): return builtin_plane_mesh(1.0)
        return None
    if mesh_path in _mesh_cache:
        return _mesh_cache[mesh_path]
    if not mesh_path.is_file():
        return None
    t = mesh_path.read_text(errors="replace")
    if not t.startswith("%YAML"):
        _mesh_cache[mesh_path] = None
        return None

    m_vc = re.search(r"m_VertexData:\s*\n\s*m_CurrentChannels:\s*(\d+)\s*\n\s*m_VertexCount:\s*(\d+)", t)
    if not m_vc or int(m_vc.group(2)) == 0:
        res = decode_compressed_mesh(t)
        _mesh_cache[mesh_path] = res
        return res
    vc = int(m_vc.group(2))

    # Parse channels (re.S so .*? spans multi-line channel entries)
    vd_start = m_vc.start()
    ch_sec = re.search(r"m_Channels:\s*\n((?:\s*-\s*stream:.*?\n\s*dimension:\s*\d+\s*\n)+)", t[vd_start:], re.S)
    channels = []
    if ch_sec:
        for cm in re.finditer(r"stream:\s*(\d+)\s*\n\s*offset:\s*(\d+)\s*\n\s*format:\s*(\d+)\s*\n\s*dimension:\s*(\d+)", ch_sec.group(1)):
            channels.append((int(cm.group(1)), int(cm.group(2)), int(cm.group(3)), int(cm.group(4))))

    # Parse streams (Unity 4/5/2017 YAML; Unity 2017 omits m_Streams and packs stream 0 tightly)
    st_sec = re.search(r"m_Streams:\s*\n((?:\s*-\s*channelMask:.*?\n\s*frequency:\s*\d+\s*\n)+)", t[vd_start:], re.S)
    streams = []
    if st_sec:
        for sm in re.finditer(r"channelMask:\s*(\d+)\s*\n\s*offset:\s*(\d+)\s*\n\s*stride:\s*(\d+)", st_sec.group(1)):
            streams.append((int(sm.group(1)), int(sm.group(2)), int(sm.group(3))))

    m_data = re.search(r"_typelessdata:\s*([0-9a-fA-F]*)", t[vd_start:])
    if not m_data or not m_data.group(1):
        _mesh_cache[mesh_path] = None
        return None
    vbytes = bytes.fromhex(m_data.group(1))
    if not streams:
        stride0 = len(vbytes) // vc if vc > 0 else 0
        if stride0 == 0:
            _mesh_cache[mesh_path] = None
            return None
        streams = [(0, 0, stride0)]

    # Extract pos(ch0), norm(ch1), uv0(ch3)
    def read_ch(ch_idx, vi):
        if ch_idx >= len(channels):
            return None
        sidx, off, fmt, dim = channels[ch_idx]
        if dim == 0 or sidx >= len(streams):
            return None
        _, s_off, s_stride = streams[sidx]
        if s_stride == 0:
            return None
        pos = s_off + vi * s_stride + off
        if fmt == 0: # float32
            if pos + dim * 4 > len(vbytes): return None
            return struct.unpack_from(f"<{dim}f", vbytes, pos)
        elif fmt == 1: # float16
            if pos + dim * 2 > len(vbytes): return None
            return struct.unpack_from(f"<{dim}e", vbytes, pos)
        return None

    verts = []
    for vi in range(vc):
        p = read_ch(0, vi) or (0.0, 0.0, 0.0)
        n = read_ch(1, vi) or (0.0, 1.0, 0.0)
        uv = read_ch(3, vi) or (0.0, 0.0)
        verts.append((p[0], p[1], p[2], n[0], n[1], n[2], uv[0], uv[1]))

    m_ib = re.search(r"m_IndexBuffer:\s*([0-9a-fA-F]*)", t)
    if not m_ib or not m_ib.group(1):
        _mesh_cache[mesh_path] = None
        return None
    ibytes = bytes.fromhex(m_ib.group(1))
    all_idx = list(struct.unpack(f"<{len(ibytes)//2}H", ibytes))

    submeshes = []
    for sm in re.finditer(r"firstByte:\s*(\d+)\s*\n\s*indexCount:\s*(\d+)\s*\n\s*topology:\s*(\d+)", t):
        fb = int(sm.group(1)) // 2
        ic = int(sm.group(2))
        topo = int(sm.group(3))
        if topo == 0 and ic >= 3:
            submeshes.append(all_idx[fb:fb+ic])
    if not submeshes:
        submeshes.append(all_idx)

    res = {"verts": verts, "submeshes": submeshes}
    _mesh_cache[mesh_path] = res
    return res

def parse_anim_length(anim_path: Path, default=0.35):
    if not anim_path or not anim_path.is_file():
        return default
    t = anim_path.read_text(errors="replace")
    times = [float(x) for x in re.findall(r"-\s*time:\s*([-+0-9.eE]+)", t)]
    if times:
        return max(0.08, min(4.0, max(times)))
    return default

# ---------- Scene / Prefab Hierarchy Parser ----------

def parse_hierarchy(path: Path, gmap):
    txt = path.read_text(errors="replace")
    docs = split_unity_docs(txt)
    gos = {}
    transforms = {}
    mfs = {}
    mrs = {}
    bcols = {}
    mcols = {}
    lights = []
    render_settings = {"fog": 0, "fog_color": (0.35, 0.43, 0.59), "fog_start": 0.0, "fog_end": 50.0, "ambient": (0.4, 0.45, 0.52)}
    monos = []

    for cid, fid, body in docs:
        if cid == 1: # GameObject
            name_m = re.search(r"m_Name:\s*(.*)", body)
            tag_m = re.search(r"m_TagString:\s*(\S+)", body)
            act_m = re.search(r"m_IsActive:\s*(\d+)", body)
            comps = [int(x) for x in re.findall(r"\{fileID:\s*(\d+)\}", body[:body.find("m_Layer:") if "m_Layer:" in body else len(body)])]
            gos[fid] = {
                "name": name_m.group(1).strip() if name_m else "",
                "tag": tag_m.group(1).strip() if tag_m else "Untagged",
                "active": (int(act_m.group(1)) != 0) if act_m else True,
                "comps": comps,
            }
        elif cid == 4: # Transform
            go_m = re.search(r"m_GameObject:\s*\{fileID:\s*(\d+)\}", body)
            rot_m = re.search(r"m_LocalRotation:\s*\{([^}]+)\}", body)
            pos_m = re.search(r"m_LocalPosition:\s*\{([^}]+)\}", body)
            scl_m = re.search(r"m_LocalScale:\s*\{([^}]+)\}", body)
            par_m = re.search(r"m_Father:\s*\{fileID:\s*(\d+)\}", body)
            transforms[fid] = {
                "go": int(go_m.group(1)) if go_m else 0,
                "rot": parse_vec4(rot_m.group(1) if rot_m else None),
                "pos": parse_vec3(pos_m.group(1) if pos_m else None),
                "scale": parse_vec3(scl_m.group(1) if scl_m else None, (1.0, 1.0, 1.0)),
                "parent": int(par_m.group(1)) if par_m else 0,
            }
        elif cid == 33: # MeshFilter
            go_m = re.search(r"m_GameObject:\s*\{fileID:\s*(\d+)\}", body)
            mm = re.search(r"m_Mesh:\s*\{fileID:\s*(\d+)(?:,\s*guid:\s*([0-9a-f]{32}))?", body)
            if go_m and mm:
                mf_fid = int(mm.group(1))
                g = mm.group(2)
                mp = gmap.get(g) if (g and g != "0000000000000000e000000000000000") else None
                mfs[int(go_m.group(1))] = (mp, mf_fid)
        elif cid == 23: # MeshRenderer
            go_m = re.search(r"m_GameObject:\s*\{fileID:\s*(\d+)\}", body)
            en_m = re.search(r"m_Enabled:\s*(\d+)", body)
            mats_m = re.search(r"m_Materials:\s*\n((?:\s*-\s*\{[^\}]+\}\s*\n)+)", body)
            mats = []
            if mats_m:
                for gm in re.finditer(r"guid:\s*([0-9a-f]{32})", mats_m.group(1)):
                    mats.append(gmap.get(gm.group(1)))
            if go_m:
                mrs[int(go_m.group(1))] = {"enabled": (int(en_m.group(1)) != 0) if en_m else True, "mats": mats}
        elif cid == 65: # BoxCollider
            go_m = re.search(r"m_GameObject:\s*\{fileID:\s*(\d+)\}", body)
            en_m = re.search(r"m_Enabled:\s*(\d+)", body)
            tr_m = re.search(r"m_IsTrigger:\s*(\d+)", body)
            sz_m = re.search(r"m_Size:\s*\{([^}]+)\}", body)
            ct_m = re.search(r"m_Center:\s*\{([^}]+)\}", body)
            if go_m:
                bcols[int(go_m.group(1))] = {
                    "enabled": (int(en_m.group(1)) != 0) if en_m else True,
                    "trigger": (int(tr_m.group(1)) != 0) if tr_m else False,
                    "size": parse_vec3(sz_m.group(1) if sz_m else None, (1, 1, 1)),
                    "center": parse_vec3(ct_m.group(1) if ct_m else None, (0, 0, 0)),
                }
        elif cid == 64: # MeshCollider
            go_m = re.search(r"m_GameObject:\s*\{fileID:\s*(\d+)\}", body)
            en_m = re.search(r"m_Enabled:\s*(\d+)", body)
            mm = re.search(r"m_Mesh:\s*\{fileID:\s*(\d+)(?:,\s*guid:\s*([0-9a-f]{32}))?", body)
            if go_m and mm:
                mf_fid = int(mm.group(1))
                g = mm.group(2)
                mp = gmap.get(g) if (g and g != "0000000000000000e000000000000000") else None
                mcols[int(go_m.group(1))] = {"enabled": (int(en_m.group(1)) != 0) if en_m else True, "mesh": (mp, mf_fid)}
        elif cid == 104: # RenderSettings
            fm = re.search(r"m_Fog:\s*(\d+)", body)
            fc = re.search(r"m_FogColor:\s*\{([^}]+)\}", body)
            fs = re.search(r"m_LinearFogStart:\s*([-+0-9.eE]+)", body)
            fe = re.search(r"m_LinearFogEnd:\s*([-+0-9.eE]+)", body)
            am = re.search(r"m_AmbientLight:\s*\{([^}]+)\}", body)
            if fm: render_settings["fog"] = int(fm.group(1))
            if fc: c = parse_color(fc.group(1)); render_settings["fog_color"] = c[:3]
            if fs: render_settings["fog_start"] = float(fs.group(1))
            if fe: render_settings["fog_end"] = float(fe.group(1))
            if am: c = parse_color(am.group(1)); render_settings["ambient"] = c[:3]
        elif cid == 108: # Light
            go_m = re.search(r"m_GameObject:\s*\{fileID:\s*(\d+)\}", body)
            tp_m = re.search(r"m_Type:\s*(\d+)", body)
            cl_m = re.search(r"m_Color:\s*\{([^}]+)\}", body)
            in_m = re.search(r"m_Intensity:\s*([-+0-9.eE]+)", body)
            if go_m:
                lights.append({
                    "go": int(go_m.group(1)),
                    "type": int(tp_m.group(1)) if tp_m else 2,
                    "color": parse_color(cl_m.group(1) if cl_m else None)[:3],
                    "intensity": float(in_m.group(1)) if in_m else 1.0,
                })
        elif cid == 114: # MonoBehaviour
            monos.append(body)

    # Resolve world matrices (with memoization)
    wm_cache = {}
    def world_mat(tid):
        if tid in wm_cache: return wm_cache[tid]
        tr = transforms.get(tid)
        if not tr: return mat_id()
        lm = mat_trs(tr["pos"], tr["rot"], tr["scale"])
        if tr["parent"] and tr["parent"] in transforms:
            wm = mat_mul(world_mat(tr["parent"]), lm)
        else:
            wm = lm
        wm_cache[tid] = wm
        return wm

    go_to_tid = {tr["go"]: tid for tid, tr in transforms.items()}

    def is_active_world(go_id):
        go = gos.get(go_id)
        if not go or not go["active"]:
            return False
        tid = go_to_tid.get(go_id)
        while tid and tid in transforms:
            g2 = gos.get(transforms[tid]["go"])
            if g2 and not g2["active"]:
                return False
            tid = transforms[tid]["parent"]
        return True

    return {
        "gos": gos, "transforms": transforms, "go_to_tid": go_to_tid, "world_mat": world_mat,
        "is_active": is_active_world, "mfs": mfs, "mrs": mrs, "bcols": bcols, "mcols": mcols,
        "lights": lights, "render_settings": render_settings, "monos": monos,
    }

# ---------- Audio Pack (11,025 Hz mono s16 BE PCM) ----------

def build_audio_pack(gmap):
    audio_files = sorted(list((ASSETS / "AudioClip").glob("*.wav")) + list((ASSETS / "AudioClip").glob("*.mp3")))
    entries = []
    blob = bytearray()
    name_to_idx = {}

    with tempfile.TemporaryDirectory() as tmp:
        for af in audio_files:
            raw_path = Path(tmp) / (af.stem + ".raw")
            # Decode to 11,025 Hz mono signed 16-bit big-endian PCM!
            cmd = ["ffmpeg", "-y", "-loglevel", "error", "-i", str(af),
                   "-ar", "11025", "-ac", "1", "-f", "s16be", str(raw_path)]
            subprocess.run(cmd, check=True)
            pcm = raw_path.read_bytes()
            samples = len(pcm) // 2
            off = len(blob)
            blob.extend(pcm)
            idx = len(entries)
            name_to_idx[af.name] = idx
            entries.append((af.name, off, samples, 11025))

    # Write audio.bin: magic 'PGAU', u32 count, [char name[32], u32 off, u32 samples, u32 rate], pcm_blob
    hdr = struct.pack(">4sI", b"PGAU", len(entries))
    for name, off, samples, rate in entries:
        nb = name.encode("ascii", errors="ignore")[:31]
        hdr += struct.pack(">32sIII", nb.ljust(32, b"\0"), off, samples, rate)
    (OUT / "audio.bin").write_bytes(hdr + blob)
    print(f"audio.bin: {len(entries)} original clips, {(len(hdr)+len(blob))/1024/1024:.2f} MB")
    return name_to_idx

# ---------- UI Texture Pack ----------

def build_ui_pack():
    entries = []
    blob = bytearray()
    for key, rel, tw, th in UI_TEXTURES:
        p = ASSETS / rel
        w, h, px = load_texture_argb(p, force_size=(tw, th))
        off = len(blob)
        blob.extend(px)
        entries.append((key, off, w, h))
    hdr = struct.pack(">4sI", b"PGUI", len(entries))
    for key, off, w, h in entries:
        kb = key.encode("ascii")[:31].ljust(32, b"\0")
        hdr += struct.pack(">32sIII", kb, off, w, h)
    (OUT / "ui.bin").write_bytes(hdr + blob)
    print(f"ui.bin: {len(entries)} original UI textures, {(len(hdr)+len(blob))/1024/1024:.2f} MB")

# ---------- Weapons Pack (All 6 original weapons) ----------

def flatten_prefab_meshes(prefab_path: Path, gmap, root_name_filter=None, max_tex=128):
    sc = parse_hierarchy(prefab_path, gmap)
    tex_map = {}
    textures = []
    batches = {} # tex_idx -> (verts[], indices[])

    def get_tex(tpath):
        key = str(tpath) if tpath else "__white__"
        if key not in tex_map:
            idx = len(textures)
            tex_map[key] = idx
            if tpath and tpath.is_file():
                textures.append(load_texture_argb(tpath, max_w=max_tex, max_h=max_tex))
            else:
                textures.append((4, 4, struct.pack(">16I", *([0xFFFFFFFF]*16))))
        return tex_map[key]

    for go_id, mf in sc["mfs"].items():
        if go_id not in sc["mrs"] or not sc["mrs"][go_id]["enabled"]:
            continue
        go_name = sc["gos"].get(go_id, {}).get("name", "")
        if root_name_filter and not root_name_filter(go_name):
            continue
        mesh = parse_mesh(mf[0], mf[1])
        if not mesh:
            continue
        tid = sc["go_to_tid"].get(go_id)
        wm = sc["world_mat"](tid) if tid else mat_id()
        mats = sc["mrs"][go_id]["mats"]

        for si, inds in enumerate(mesh["submeshes"]):
            mat_p = mats[si] if si < len(mats) else (mats[0] if mats else None)
            mat = parse_material(mat_p, gmap) if mat_p else {"tex": None, "color": (1,1,1,1), "uv_scale": (1,1), "uv_offset": (0,0)}
            if mat["tex"] is None and ("arm" in go_name.lower() or "hand" in go_name.lower() or (mat_p and mat_p.stem.lower().startswith("player"))):
                p_arm = ASSETS / "Texture2D" / "player.png"
                if p_arm.is_file():
                    mat["tex"] = p_arm
            t_idx = get_tex(mat["tex"])
            if t_idx not in batches:
                batches[t_idx] = ([], [])
            bverts, binds = batches[t_idx]
            cr, cg, cb, ca = mat["color"]
            # Boost slightly because Unity mobile shader uses lighting/2x tint
            cr = min(1.0, cr * 1.45); cg = min(1.0, cg * 1.45); cb = min(1.0, cb * 1.45)
            us, vs = mat["uv_scale"]
            uo, vo = mat["uv_offset"]

            remap = {}
            for ii in inds:
                if ii >= len(mesh["verts"]): continue
                if ii not in remap:
                    vx, vy, vz, nx, ny, nz, u, v = mesh["verts"][ii]
                    wx, wy, wz = xform_pt(wm, (vx, vy, vz))
                    wnx, wny, wnz = xform_dir(wm, (nx, ny, nz))
                    # Simple directional sun shading so blocky 3D shapes read crisply
                    shade = 0.68 + 0.32 * max(0.0, wnx * 0.35 + wny * 0.78 + wnz * 0.45)
                    # Unity v=0 bottom -> Xenos/D3D v=0 top
                    fu = u * us + uo
                    fv = 1.0 - (v * vs + vo)
                    remap[ii] = len(bverts)
                    bverts.append((wx, wy, wz, cr * shade, cg * shade, cb * shade, ca, fu, fv))
                binds.append(remap[ii])

    return textures, batches

def pack_tex_list(textures):
    blob = bytearray()
    meta = []
    for w, h, px in textures:
        meta.append((len(blob), w, h))
        blob.extend(px)
    out = struct.pack(">I", len(meta))
    for off, w, h in meta:
        out += struct.pack(">III", off, w, h)
    out += struct.pack(">I", len(blob)) + blob
    return out

def pack_batches(batches):
    # Split batches if verts exceed 60,000 (uint16 index safety for Xenos)
    chunks = []
    for tidx in sorted(batches.keys()):
        bverts, binds = batches[tidx]
        if not binds: continue
        if len(bverts) <= 60000 and len(binds) <= 60000:
            chunks.append((tidx, bverts, binds))
        else:
            # Split cleanly by triangles
            for start in range(0, len(binds), 45000):
                sub_i = binds[start:start+45000]
                remap = {}
                sv = []
                si = []
                for oi in sub_i:
                    if oi not in remap:
                        remap[oi] = len(sv)
                        sv.append(bverts[oi])
                    si.append(remap[oi])
                chunks.append((tidx, sv, si))
    out = struct.pack(">I", len(chunks))
    for tidx, bv, bi in chunks:
        out += struct.pack(">III", tidx, len(bv), len(bi))
        for v in bv:
            out += struct.pack(">9f", *v)
        for idx in bi:
            out += struct.pack(">H", idx)
        if (len(bi) & 1) != 0:
            out += b"\x00\x00" # keep 4-byte alignment
    return out

def build_weapons_pack(gmap, audio_map):
    out = struct.pack(">4sI", b"PGWP", len(WEAPON_FILES))
    for wi, wf in enumerate(WEAPON_FILES):
        wp = ASSETS / "Resources" / "Weapons" / wf
        t = wp.read_text(errors="replace")
        tag = re.search(r"m_TagString:\s*(\S+)", t).group(1)
        def gf(pat, d=0.0):
            m = re.search(pat, t)
            return float(m.group(1)) if m else d
        def gi(pat, d=0):
            m = re.search(pat, t)
            return int(m.group(1)) if m else d
        def gwav(field):
            m = re.search(rf"{field}:\s*\{{fileID:\s*\d+,\s*guid:\s*([0-9a-f]{{32}})", t)
            if m and m.group(1) in gmap:
                return audio_map.get(gmap[m.group(1)].name, -1)
            return -1

        is_serial = gi(r"isSerialShooting:\s*(\d+)")
        init_ammo = gi(r"InitialAmmo:\s*(\d+)")
        clip_sz   = gi(r"ammoInClip:\s*(\d+)")
        max_ammo  = gi(r"maxAmmo:\s*(\d+)")
        is_melee  = gi(r"isMelee:\s*(\d+)")
        w_range   = gf(r"range:\s*([-+0-9.eE]+)", 3.0)
        damage    = gi(r"damage:\s*(\d+)", 50)
        spd_mod   = gf(r"speedModifier:\s*([-+0-9.eE]+)", 1.0)
        prob      = gi(r"Probability:\s*(\d+)", 1)
        dr_m = re.search(r"damageRange:\s*\{([^}]+)\}", t)
        dr_x = float(re.search(r"x:\s*([-+0-9.eE]+)", dr_m.group(1)).group(1)) if dr_m else -15.0
        dr_y = float(re.search(r"y:\s*([-+0-9.eE]+)", dr_m.group(1)).group(1)) if dr_m else 15.0
        gp_m = re.search(r"gunPosition:\s*\{([^}]+)\}", t)
        gun_pos = parse_vec3(gp_m.group(1) if gp_m else None, (0.0, -1.7, 0.13))

        sfx_shoot  = gwav("shoot")
        sfx_reload = gwav("reload")
        sfx_empty  = gwav("empty")

        # Lookup Shoot / Reload animation durations from referenced .anim files
        guids = set(re.findall(r"guid:\s*([0-9a-f]{32})", t))
        shoot_len = 0.25 if not is_serial else 0.12
        reload_len = 1.2
        for g in guids:
            ap = gmap.get(g)
            if ap and ap.suffix == ".anim":
                if ap.stem.lower() == "shoot":
                    shoot_len = parse_anim_length(ap, shoot_len)
                elif ap.stem.lower() == "reload":
                    reload_len = parse_anim_length(ap, reload_len)

        # Flatten actual original 3D weapon + arms mesh!
        textures, batches = flatten_prefab_meshes(wp, gmap, max_tex=128)
        tex_blob = pack_tex_list(textures)
        mesh_blob = pack_batches(batches)

        # Keep nice display names matching classic PG3D 2.7 tags
        nice_names = {
            "FirstPistol": "PIXEL GUN",
            "FirstShotgun": "SHOTGUN",
            "UziWeapon": "UZI",
            "Colt45Weapon": "COLT .45",
            "M249MachinegunWeapon": "M249",
            "MinersWeapon": "PICKAXE",
        }
        disp = nice_names.get(tag, tag).encode("ascii")[:31].ljust(32, b"\0")
        tag_b = tag.encode("ascii")[:31].ljust(32, b"\0")
        out += struct.pack(
            ">32s32siiiiiiiii8f",
            disp, tag_b,
            is_serial, is_melee, init_ammo, clip_sz, max_ammo, damage, prob,
            sfx_shoot, sfx_reload,
            float(sfx_empty), w_range, spd_mod, dr_x, dr_y,
            gun_pos[0], gun_pos[1], gun_pos[2],
        )
        out += struct.pack(">2f", shoot_len, reload_len)
        out += tex_blob + mesh_blob
        print(f"  weapon[{wi}] {tag:22s} dmg={damage}({dr_x:.0f}..{dr_y:.0f}) clip={clip_sz}/{max_ammo} auto={is_serial} melee={is_melee} spd={spd_mod} shoot={shoot_len:.2f}s rel={reload_len:.2f}s mesh={len(mesh_blob)}B")

    (OUT / "weapons.bin").write_bytes(out)
    print(f"weapons.bin: {len(out)/1024/1024:.2f} MB")

# ---------- Enemies Pack (All 7 original enemies + all 27 level skins!) ----------

def build_enemies_pack(gmap, audio_map):
    # Collect all level-specific enemy skins from Resources/skins/level1..7/
    skins = []
    for lv in range(1, 8):
        sdir = ASSETS / "Resources" / "skins" / f"level{lv}"
        if not sdir.is_dir(): continue
        for sp in sorted(sdir.glob("*.png")):
            w, h, px = load_texture_argb(sp, max_w=64, max_h=64)
            skins.append((sp.stem, lv, w, h, px))

    out = struct.pack(">4sII", b"PGEN", len(ENEMY_FILES), len(skins))
    for ei, ef in enumerate(ENEMY_FILES):
        ep = ASSETS / "GameObject" / ef
        t = ep.read_text(errors="replace")
        def gf(pat, d=0.0):
            m = re.search(pat, t)
            return float(m.group(1)) if m else d
        def gi(pat, d=0):
            m = re.search(pat, t)
            return int(m.group(1)) if m else d
        def gwav(field):
            m = re.search(rf"{field}:\s*\{{fileID:\s*\d+,\s*guid:\s*([0-9a-f]{{32}})", t)
            if m and m.group(1) in gmap:
                return audio_map.get(gmap[m.group(1)].name, -1)
            return -1

        hp = gf(r"health:\s*([-+0-9.eE]+)", 100.0)
        spd_walk = gf(r"notAttackingSpeed:\s*([-+0-9.eE]+)", 1.0)
        spd_atk  = gf(r"attackingSpeed:\s*([-+0-9.eE]+)", 1.5)
        atk_dist = gf(r"attackDistance:\s*([-+0-9.eE]+)", 3.0)
        t_hit    = gf(r"timeToHit:\s*([-+0-9.eE]+)", 2.0)
        det_rad  = gf(r"detectRadius:\s*([-+0-9.eE]+)", 17.0)
        dmg      = gi(r"damagePerHit:\s*(\d+)", 1)
        score    = gi(r"scorePerKill:\s*(\d+)", 50)

        sfx_hurt  = gwav("hurt")
        sfx_voice = gwav("voice")
        sfx_bite  = gwav("bite")
        sfx_death = gwav("death")

        # Extract the model child name (for SkinsManager: "<modelName>_Level<N>")
        sc = parse_hierarchy(ep, gmap)
        model_name = ef.replace(".prefab", "")
        for go_id, go in sc["gos"].items():
            if go["name"].startswith("Enemy") and go["name"] != ef.replace(".prefab", ""):
                model_name = go["name"]
                break

        # Flatten enemy 3D meshes centered at feet (y >= 0)
        textures, batches = flatten_prefab_meshes(ep, gmap, max_tex=64)
        # Normalize enemy bottom Y to 0.0 so enemies stand cleanly on real map floors!
        min_y = 1e9
        max_y = -1e9
        for bv, _ in batches.values():
            for v in bv:
                if v[1] < min_y: min_y = v[1]
                if v[1] > max_y: max_y = v[1]
        if min_y < 1e8:
            for tidx in list(batches.keys()):
                bv, bi = batches[tidx]
                batches[tidx] = ([(v[0], v[1] - min_y, v[2], v[3], v[4], v[5], v[6], v[7], v[8]) for v in bv], bi)
            height = max(0.8, max_y - min_y)
        else:
            height = 1.8

        nb = model_name.encode("ascii")[:31].ljust(32, b"\0")
        fb = ef.encode("ascii")[:31].ljust(32, b"\0")
        out += struct.pack(">32s32s7f6i", nb, fb, hp, spd_walk, spd_atk, atk_dist, t_hit, det_rad, height,
                           dmg, score, sfx_hurt, sfx_voice, sfx_bite, sfx_death)
        out += pack_tex_list(textures) + pack_batches(batches)
        print(f"  enemy[{ei}] {ef:14s} model={model_name:8s} hp={hp:5.0f} spd={spd_atk:.1f} dmg={dmg} h={height:.2f}")

    # Append all 27 level skins
    for sname, lv, w, h, px in skins:
        sb = sname.encode("ascii")[:31].ljust(32, b"\0")
        out += struct.pack(">32sIIII", sb, lv, w, h, len(px)) + px

    (OUT / "enemies.bin").write_bytes(out)
    print(f"enemies.bin: {len(ENEMY_FILES)} enemies, {len(skins)} skins, {len(out)/1024/1024:.2f} MB")

# ---------- Level Scene Pack (All 7 campaign + Level2 bonus) ----------

def build_level_pack(lvl_idx, scene_file, disp_name, music_name, loading_png, skin_level, gmap, audio_map):
    sp = ASSETS / "Sourсe" / "Scenes" / scene_file
    sc = parse_hierarchy(sp, gmap)

    # Identify exact ZombieCreator enemy prefab indices
    txt = sp.read_text(errors="replace")
    zc_m = re.search(r"zombiePrefabs:\n((?:  - \{fileID:[^\n]+\n)+)", txt)
    z_indices = []
    if zc_m:
        for gm in re.finditer(r"guid:\s*([0-9a-f]{32})", zc_m.group(1)):
            p = gmap.get(gm.group(1))
            if p and p.name in ENEMY_FILES:
                z_indices.append(ENEMY_FILES.index(p.name))
    while len(z_indices) < 3:
        z_indices.append(0)
    z_indices = z_indices[:3]

    # Collect Player spawn, Portal, EnemyCreationZones, BonusCreationZones, BoxColliders
    player_spawn = (0.0, 2.0, 0.0)
    player_yaw = 0.0
    portal_pos = (0.0, 1.0, 0.0)
    portal_valid = 0
    enemy_zones = []
    bonus_zones = []
    colliders = [] # (cx, cy, cz, hx, hy, hz) world-space AABBs

    for go_id, go in sc["gos"].items():
        tag = go["tag"]
        tid = sc["go_to_tid"].get(go_id)
        if not tid: continue
        wm = sc["world_mat"](tid)
        pos = (wm[12], wm[13], wm[14])
        if tag == "Player":
            player_spawn = pos
            fwd = xform_dir(wm, (0.0, 0.0, 1.0))
            player_yaw = math.atan2(fwd[0], fwd[2])
        elif tag == "Portal":
            portal_pos = pos
            portal_valid = 1
        elif tag == "EnemyCreationZone":
            bc = sc["bcols"].get(go_id)
            sx = abs(wm[0]) + abs(wm[4]) + abs(wm[8])
            sz = abs(wm[2]) + abs(wm[6]) + abs(wm[10])
            w = (bc["size"][0] if bc else 4.0) * max(0.5, sx)
            d = (bc["size"][2] if bc else 4.0) * max(0.5, sz)
            c = xform_pt(wm, bc["center"]) if bc else pos
            enemy_zones.append((c[0] - w*0.5, c[1], c[2] - d*0.5, w, d))
        elif tag == "BonusCreationZone":
            bc = sc["bcols"].get(go_id)
            sx = abs(wm[0]) + abs(wm[4]) + abs(wm[8])
            sz = abs(wm[2]) + abs(wm[6]) + abs(wm[10])
            w = (bc["size"][0] if bc else 4.0) * max(0.5, sx)
            d = (bc["size"][2] if bc else 4.0) * max(0.5, sz)
            c = xform_pt(wm, bc["center"]) if bc else pos
            bonus_zones.append((c[0] - w*0.5, c[1], c[2] - d*0.5, w, d))

    # Build real collision AABBs from enabled non-trigger BoxColliders + MeshColliders!
    for go_id, bc in sc["bcols"].items():
        if not bc["enabled"] or bc["trigger"]: continue
        go = sc["gos"].get(go_id)
        if not go or go["tag"] in ("Player", "PlayerGun", "EnemyCreationZone", "BonusCreationZone", "Portal"):
            continue
        if not sc["is_active"](go_id): continue
        tid = sc["go_to_tid"].get(go_id)
        if not tid: continue
        wm = sc["world_mat"](tid)
        # Transform 8 corners of local box to world AABB
        cx, cy, cz = bc["center"]
        hx, hy, hz = bc["size"][0]*0.5, bc["size"][1]*0.5, bc["size"][2]*0.5
        mn = [1e9, 1e9, 1e9]; mx = [-1e9, -1e9, -1e9]
        for dx in (-hx, hx):
            for dy in (-hy, hy):
                for dz in (-hz, hz):
                    wp = xform_pt(wm, (cx+dx, cy+dy, cz+dz))
                    for a in range(3):
                        if wp[a] < mn[a]: mn[a] = wp[a]
                        if wp[a] > mx[a]: mx[a] = wp[a]
        colliders.append((mn[0], mn[1], mn[2], mx[0], mx[1], mx[2]))

    # Also build render batches + coarse floor/wall AABBs from scene MeshRenderers (skip Player/HUD/Portal)
    tex_map = {}
    textures = []
    batches = {}
    scene_min = [1e9, 1e9, 1e9]
    scene_max = [-1e9, -1e9, -1e9]
    rs = sc["render_settings"]
    amb = rs["ambient"]

    # Find dominant directional light (if any) for crisp shading matching the original scene!
    sun_dir = (0.35, 0.80, 0.45)
    for lt in sc["lights"]:
        if lt["type"] == 1: # Directional
            tid = sc["go_to_tid"].get(lt["go"])
            if tid:
                d = xform_dir(sc["world_mat"](tid), (0.0, 0.0, -1.0))
                sun_dir = (d[0], max(0.2, d[1]), d[2])
                break

    def get_tex(tpath):
        key = str(tpath) if tpath else "__white__"
        if key not in tex_map:
            idx = len(textures)
            tex_map[key] = idx
            if tpath and tpath.is_file():
                textures.append(load_texture_argb(tpath, max_w=128, max_h=128))
            else:
                textures.append((4, 4, struct.pack(">16I", *([0xFFFFFFFF]*16))))
        return tex_map[key]

    skip_tags = {"Player", "PlayerGun", "MainCamera", "EnemyCreationZone", "BonusCreationZone", "Portal"}
    col_tris = [] # world-space collision triangles from enabled MeshColliders (capped cleanly)
    tri_count_total = 0

    for go_id, mf in sc["mfs"].items():
        go = sc["gos"].get(go_id)
        if not go or go["tag"] in skip_tags: continue
        if not sc["is_active"](go_id): continue
        mr = sc["mrs"].get(go_id)
        if not mr or not mr["enabled"]: continue
        mesh = parse_mesh(mf[0], mf[1])
        if not mesh: continue
        tid = sc["go_to_tid"].get(go_id)
        wm = sc["world_mat"](tid) if tid else mat_id()
        mats = mr["mats"]
        mc = sc["mcols"].get(go_id)
        add_col = (mc is not None and mc["enabled"])

        for si, inds in enumerate(mesh["submeshes"]):
            mat_p = mats[si] if si < len(mats) else (mats[0] if mats else None)
            mat = parse_material(mat_p, gmap) if mat_p else {"tex": None, "color": (1,1,1,1), "uv_scale": (1,1), "uv_offset": (0,0)}
            t_idx = get_tex(mat["tex"])
            if t_idx not in batches:
                batches[t_idx] = ([], [])
            bverts, binds = batches[t_idx]
            cr, cg, cb, ca = mat["color"]
            # Unity 4 Mobile/Diffuse uses 1.0 + ambient; brighten moderately to match original mobile look without EXR lightmaps
            base_r = min(1.0, cr * 1.45)
            base_g = min(1.0, cg * 1.45)
            base_b = min(1.0, cb * 1.45)
            us, vs = mat["uv_scale"]
            uo, vo = mat["uv_offset"]

            # Transform vertices once per submesh
            remap = {}
            world_pts = {}
            for ii in inds:
                if ii >= len(mesh["verts"]): continue
                if ii not in remap:
                    vx, vy, vz, nx, ny, nz, u, v = mesh["verts"][ii]
                    wx, wy, wz = xform_pt(wm, (vx, vy, vz))
                    wnx, wny, wnz = xform_dir(wm, (nx, ny, nz))
                    for a, val in enumerate((wx, wy, wz)):
                        if val < scene_min[a]: scene_min[a] = val
                        if val > scene_max[a]: scene_max[a] = val
                    ndotl = max(0.0, wnx*sun_dir[0] + wny*sun_dir[1] + wnz*sun_dir[2])
                    lr = min(1.0, max(0.38, amb[0] + 0.62 * ndotl + 0.20) * base_r)
                    lg = min(1.0, max(0.38, amb[1] + 0.62 * ndotl + 0.20) * base_g)
                    lb = min(1.0, max(0.38, amb[2] + 0.62 * ndotl + 0.20) * base_b)
                    fu = u * us + uo
                    fv = 1.0 - (v * vs + vo)
                    remap[ii] = len(bverts)
                    world_pts[ii] = (wx, wy, wz)
                    bverts.append((wx, wy, wz, lr, lg, lb, ca, fu, fv))
                binds.append(remap[ii])

            # Emit real collision triangles for MeshCollider objects!
            if add_col and len(col_tris) < 12000:
                for k in range(0, len(inds) - 2, 3):
                    a, b, c = inds[k], inds[k+1], inds[k+2]
                    if a in world_pts and b in world_pts and c in world_pts:
                        col_tris.append((world_pts[a], world_pts[b], world_pts[c]))
            tri_count_total += len(inds) // 3

    # Fallback bounds & spawn zones if scene lacks them (e.g., Level2.unity)
    if scene_min[0] > scene_max[0]:
        scene_min, scene_max = [-20, 0, -20], [20, 10, 20]
    if not enemy_zones:
        enemy_zones.append((player_spawn[0] - 12.0, player_spawn[1], player_spawn[2] - 12.0, 24.0, 24.0))
    if not bonus_zones:
        bonus_zones = list(enemy_zones)

    music_id = audio_map.get(music_name, -1)
    tex_blob = pack_tex_list(textures)
    mesh_blob = pack_batches(batches)

    # Header: magic 'PGLV', metadata, zones, box colliders, collision tris, textures, mesh batches
    hdr = struct.pack(
        ">4s32siiiii3f4f3f3f4f3i",
        b"PGLV",
        disp_name.encode("ascii")[:31].ljust(32, b"\0"),
        skin_level, music_id, portal_valid,
        rs["fog"], len(enemy_zones),
        player_spawn[0], player_spawn[1], player_spawn[2],
        player_yaw, portal_pos[0], portal_pos[1], portal_pos[2],
        rs["fog_color"][0], rs["fog_color"][1], rs["fog_color"][2],
        rs["ambient"][0], rs["ambient"][1], rs["ambient"][2],
        rs["fog_start"], max(rs["fog_end"], rs["fog_start"] + 1.0), scene_min[1], scene_max[1],
        z_indices[0], z_indices[1], z_indices[2],
    )
    hdr += struct.pack(">6f", scene_min[0], scene_min[1], scene_min[2], scene_max[0], scene_max[1], scene_max[2])
    for ez in enemy_zones:
        hdr += struct.pack(">5f", *ez)
    hdr += struct.pack(">I", len(bonus_zones))
    for bz in bonus_zones:
        hdr += struct.pack(">5f", *bz)
    hdr += struct.pack(">I", len(colliders))
    for col in colliders:
        hdr += struct.pack(">6f", *col)
    hdr += struct.pack(">I", len(col_tris))
    for p0, p1, p2 in col_tris:
        hdr += struct.pack(">9f", p0[0], p0[1], p0[2], p1[0], p1[1], p1[2], p2[0], p2[1], p2[2])

    lvl_file = OUT / f"level_{lvl_idx}.bin"
    lvl_file.write_bytes(hdr + tex_blob + mesh_blob)
    print(f"  level_{lvl_idx}.bin ({disp_name:10s}) tex={len(textures):3d} tris={tri_count_total:6d} colBox={len(colliders):3d} colTri={len(col_tris):5d} zones={len(enemy_zones):2d} size={(len(hdr)+len(tex_blob)+len(mesh_blob))/1024/1024:.2f} MB")

def main():
    if not ASSETS.is_dir():
        print(f"ERROR: {ASSETS} not found. Place PixelArchives/PG3D-2.7 under upstream/PG3D-2.7.", file=sys.stderr)
        return 1
    OUT.mkdir(parents=True, exist_ok=True)
    print("Indexing PG3D-2.7 asset GUIDs...")
    gmap = index_guids()
    print(f"Indexed {len(gmap)} assets.")

    audio_map = build_audio_pack(gmap)
    build_ui_pack()
    build_weapons_pack(gmap, audio_map)
    build_enemies_pack(gmap, audio_map)

    print("Converting all 8 original PG3D-2.7 scenes...")
    for i, (sf, name, music, load_png, slv) in enumerate(LEVEL_DEFS):
        build_level_pack(i, sf, name, music, load_png, slv, gmap, audio_map)

    # Write compact manifest.bin
    m = struct.pack(">4sIII", b"PGMF", len(LEVEL_DEFS), len(WEAPON_FILES), len(ENEMY_FILES))
    for i, (sf, name, music, load_png, slv) in enumerate(LEVEL_DEFS):
        nb = name.encode("ascii")[:31].ljust(32, b"\0")
        m += struct.pack(">32sIII", nb, i, slv, audio_map.get(music, -1))
    (OUT / "manifest.bin").write_bytes(m)

    total = sum(p.stat().st_size for p in OUT.glob("*.bin"))
    print(f"\nDONE! Original PG3D-2.7 Xbox 360 pack written to {OUT} ({total/1024/1024:.2f} MB total)")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
