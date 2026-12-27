#!/usr/bin/env python3
"""Готовит кабину для игры: python3 tools/art/cockpit.py исходник.glb game/cockpit

Исходник собран в three.js: сотни мелких деталей, и каждая стала бы отдельной отрисовкой.
Безымянные детали склеиваются по материалам, именованные остаются: их оживляет game/cockpit.gd.
Рисунки краски сохраняются рядом отдельными файлами, надписи рисует сама игра.
"""
import json, struct, sys
from pathlib import Path
import numpy as np

PAINT = ["mid", "light", "dark", "black", "orange"]  # порядок, в котором краска встречается в исходнике

src, out = Path(sys.argv[1]).read_bytes(), Path(sys.argv[2])
size = struct.unpack_from("<I", src, 12)[0]
doc, blob = json.loads(src[20:20 + size]), src[28 + size:]


def view(i):
    v = doc["bufferViews"][i]
    return blob[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]]


def accessor(i):
    a = doc["accessors"][i]
    kind = {5126: "<f4", 5125: "<u4", 5123: "<u2"}[a["componentType"]]
    n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[a["type"]]
    assert doc["bufferViews"][a["bufferView"]].get("byteStride", 4 * n) == 4 * n, "данные вперемешку не поддержаны"
    return np.frombuffer(view(a["bufferView"]), kind, a["count"] * n, a.get("byteOffset", 0)).reshape(-1, n)


def local(n):
    if "matrix" in n:
        return np.array(n["matrix"]).reshape(4, 4).T
    x, y, z, w = n.get("rotation", [0, 0, 0, 1])
    m = np.eye(4)
    m[:3, :3] = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                          [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                          [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]) * np.array(n.get("scale", [1, 1, 1]))
    m[:3, 3] = n.get("translation", [0, 0, 0])
    return m


materials, names, painted = [], {}, 0
for i, m in enumerate(doc["materials"]):
    m = json.loads(json.dumps(m))
    tex = m.get("pbrMetallicRoughness", {}).pop("baseColorTexture", None)
    if tex and "KHR_materials_unlit" not in m.get("extensions", {}):
        m["name"] = PAINT[painted]
        painted += 1
        image = doc["images"][doc["textures"][tex["index"]]["source"]]
        (out / (m["name"] + ".png")).write_bytes(view(image["bufferView"]))
    materials.append(m)

same = [materials.index(m) for m in materials]  # одинаковые материалы считаем одним
groups, named, points = {}, [], []  # склеенное по материалам; именованное; точки привязки


def walk(i, parent):
    n = doc["nodes"][i]
    m, name = parent @ local(n), n.get("name", "")
    if name == "glass_projection":
        return
    if name == "radar":
        points.append((name, m[:3, 3].tolist()))
    if "mesh" in n:
        for p in doc["meshes"][n["mesh"]]["primitives"]:
            if p.get("mode", 4) != 4:
                continue
            a = p["attributes"]
            pos = accessor(a["POSITION"]) @ m[:3, :3].T + m[:3, 3]
            nor = accessor(a["NORMAL"]) @ np.linalg.inv(m[:3, :3])
            nor = nor / np.maximum(np.linalg.norm(nor, axis=1, keepdims=True), 1e-9)
            uv = accessor(a["TEXCOORD_0"]) if "TEXCOORD_0" in a else np.zeros((len(pos), 2))
            idx = accessor(p["indices"]).ravel() if "indices" in p else np.arange(len(pos))
            if name:  # картинка на приборе: верх там, где v = 0
                uv = np.column_stack([uv[:, 0], 1 - uv[:, 1]])
                named.append((name, p["material"], pos, nor, uv, idx))
            else:
                groups.setdefault(same[p["material"]], []).append((pos, nor, uv, idx))
    for c in n.get("children", []):
        walk(c, m)


for r in doc["scenes"][doc.get("scene", 0)]["nodes"]:
    walk(r, np.eye(4))

parts = []
for mat, g in groups.items():
    base = np.cumsum([0] + [len(p[0]) for p in g[:-1]])
    parts.append((materials[mat].get("name", f"glow_{mat}"), mat, *[np.concatenate([p[k] for p in g]) for k in range(3)],
                  np.concatenate([p[3] + b for p, b in zip(g, base)])))
parts += named

new = {"asset": {"version": "2.0"}, "scene": 0, "nodes": [], "meshes": [], "accessors": [], "bufferViews": [], "materials": [],
       "extensionsUsed": ["KHR_materials_unlit"]}
data, used = bytearray(), {}


def put(a, kind, target):
    a = np.ascontiguousarray(a, "<u4" if kind == "SCALAR" else "<f4")
    new["bufferViews"].append({"buffer": 0, "byteOffset": len(data), "byteLength": a.nbytes, "target": target})
    acc = {"bufferView": len(new["bufferViews"]) - 1, "componentType": 5125 if kind == "SCALAR" else 5126, "count": len(a), "type": kind}
    if kind == "VEC3":
        acc["min"], acc["max"] = a.min(0).tolist(), a.max(0).tolist()
    new["accessors"].append(acc)
    data.extend(a.tobytes())
    return len(new["accessors"]) - 1


for name, mat, pos, nor, uv, idx in parts:
    if mat not in used:
        used[mat] = len(new["materials"])
        new["materials"].append(materials[mat])
    new["meshes"].append({"name": name, "primitives": [{"attributes": {
        "POSITION": put(pos, "VEC3", 34962), "NORMAL": put(nor, "VEC3", 34962), "TEXCOORD_0": put(uv, "VEC2", 34962)},
        "indices": put(idx, "SCALAR", 34963), "material": used[mat]}]})
    new["nodes"].append({"name": name, "mesh": len(new["meshes"]) - 1})
for name, p in points:
    new["nodes"].append({"name": name, "translation": p})
new["scenes"] = [{"nodes": list(range(len(new["nodes"])))}]
new["buffers"] = [{"byteLength": len(data)}]
head = json.dumps(new, ensure_ascii=False).encode()
head += b" " * (-len(head) % 4)
data += b"\0" * (-len(data) % 4)
(out / "cockpit.glb").write_bytes(struct.pack("<4sII", b"glTF", 2, 28 + len(head) + len(data)) + struct.pack("<I4s", len(head), b"JSON") + head
                                 + struct.pack("<I4s", len(data), b"BIN\0") + data)
print(f"деталей было {len(doc['nodes'])}, стало {len(parts)}: {[p[0] for p in parts]}, треугольников {sum(len(p[5]) for p in parts) // 3}")
