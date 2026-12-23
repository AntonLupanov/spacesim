"""Бесшовные текстуры мелкого рельефа. Запуск: python3 tools/art/detail.py
RG — нормаль, B — высота (0..1), A — пятна альбедо (0..1)."""
import os
import numpy as np
from PIL import Image

N = 1024
OUT = os.path.join(os.path.dirname(__file__), "..", "..", "game", "textures")
f = np.fft.fftfreq(N) * N
R = np.hypot(*np.meshgrid(f, f, indexing="ij"))
R[0, 0] = 1


def noise(rng, power, lo=1, hi=N):  # периодический шум со спектром 1/f^power
    s = np.fft.fft2(rng.standard_normal((N, N))) / R**power * (R >= lo) * (R <= hi)
    v = np.fft.ifft2(s).real
    return v / v.std()


def stamps(rng, h, count, rmin, rmax, kind):
    y, x = np.mgrid[0:N, 0:N]
    for _ in range(count):
        r = rmin * (rmax / rmin) ** (rng.random() ** 2.2)
        cx, cy = rng.random(2) * N
        w = int(r * 1.7) + 2
        ix, iy = np.meshgrid(np.arange(-w, w + 1), np.arange(-w, w + 1))
        px, py = (int(cx) + ix) % N, (int(cy) + iy) % N
        a = rng.random() * np.pi
        k = 1 if kind == "crater" else rng.uniform(1, 1.5)
        dx, dy = ix * np.cos(a) + iy * np.sin(a), (iy * np.cos(a) - ix * np.sin(a)) * k
        d = np.hypot(dx, dy) / r
        if kind == "crater":
            v = np.where(d < 1, (d**2 - 1) * 0.35 + 0.1 * d**2, 0.1 * np.clip(1 - (d - 1) / 0.6, 0, 1) ** 2) * r
            h[py, px] += v
        else:
            v = np.sqrt(np.clip(1 - d**2, 0, 1)) * r * rng.uniform(0.35, 0.7)
            h[py, px] = np.maximum(h[py, px], h[int(cy) % N, int(cx) % N] + v - r * 0.1) * (d < 1) + h[py, px] * (d >= 1)


def flat(h, lo=7):  # без крупных пятен: иначе повтор плитки виден сеткой
    v = np.fft.ifft2(np.fft.fft2(h) * (1 - np.exp(-(R / lo) ** 4))).real
    return v


def save(name, h, strength, tint):
    h = flat(h)
    gx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) / 2 * strength
    gy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) / 2 * strength
    l = np.sqrt(gx**2 + gy**2 + 1)
    lo, hi = np.percentile(h, [0.5, 99.5])
    ch = [-gx / l * 0.5 + 0.5, -gy / l * 0.5 + 0.5, np.clip((h - lo) / (hi - lo), 0, 1), np.clip(tint * 0.18 + 0.5, 0, 1)]
    Image.fromarray((np.dstack(ch) * 255 + 0.5).astype(np.uint8), "RGBA").save(os.path.join(OUT, name))


rng = np.random.default_rng(7)
# Грунт: ровный ледяной реголит с кратерами-оспинами и щебнем.
g = noise(rng, 1.9) * 5 + noise(rng, 1.0, 20) * 0.9
stamps(rng, g, 260, 4, 20, "crater")
stamps(rng, g, 2600, 1.6, 11, "rock")
save("ground.png", g, 0.75, noise(rng, 1.3, 4))
# Лёд на кручах: вытянутые по вертикали рёбра, трещины и сколы.
v = noise(rng, 1.7) * 7
r1 = noise(rng, 1.5, 3)
v += -np.abs(r1) ** 0.6 * 9
warp = (noise(rng, 2.0, 1, 24) * 18).astype(int)
yy, xx = np.mgrid[0:N, 0:N]
strata = np.sin((yy + warp) * 2 * np.pi * 14 / N) + 0.5 * np.sin((yy + warp) * 2 * np.pi * 37 / N)
v += strata * 1.6 + noise(rng, 0.9, 30) * 0.7
save("cliff.png", v, 0.7, noise(rng, 1.2, 4))
# Профиль полос Сатурна по широте и тонкая структура колец.
n = np.arange(1024)
def line(rng, power, lo):
    s = np.fft.fft(rng.standard_normal(2048)); ff = np.abs(np.fft.fftfreq(2048) * 2048); ff[0] = 1
    v = np.fft.ifft(s / ff**power * (ff >= lo)).real[:1024]
    return v / v.std()
b = line(rng, 0.9, 6)
c0, c1, c2 = np.array([0.60, 0.47, 0.31]), np.array([0.90, 0.79, 0.58]), np.array([0.97, 0.92, 0.80])
t = np.clip(b * 0.22 + 0.55, 0, 1)[:, None]
col = np.where(t < 0.6, c0 + (c1 - c0) * t / 0.6, c1 + (c2 - c1) * (t - 0.6) / 0.4)
Image.fromarray((np.repeat(col[:, None, :], 4, 1) * 255).astype(np.uint8)).save(os.path.join(OUT, "saturn_bands.png"))
r = 1.2 + n / 1024 * 1.1  # радиус в долях радиуса Сатурна
a = np.zeros(1024)
a[(r > 1.24) & (r < 1.53)] = 0.18
a[(r > 1.53) & (r < 1.95)] = 0.92
a[(r > 1.95) & (r < 2.03)] = 0.06
a[(r > 2.03) & (r < 2.27)] = 0.62
a[(r > 2.211) & (r < 2.217)] = 0.03
a = np.clip(a * (1 + 0.17 * line(rng, 0.5, 4)), 0, 1)
Image.fromarray((np.repeat(a[:, None], 4, 1) * 255).astype(np.uint8)).save(os.path.join(OUT, "rings.png"))
