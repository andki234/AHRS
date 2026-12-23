# SPDX-License-Identifier: GPL-3.0-or-later
"""Calibration calculations. No screen, no hardware."""
import math


def solve(a, b):
    """Solve a x = b with pivoting. Raises ValueError when the data does not determine x."""
    n = len(b)
    m = [list(r) + [v] for r, v in zip(a, b, strict=True)]
    size = max(abs(v) for r in a for v in r)
    for i in range(n):
        p = max(range(i, n), key=lambda r: abs(m[r][i]))
        if abs(m[p][i]) <= 1e-12 * size:
            raise ValueError("not enough different positions")
        m[i], m[p] = m[p], m[i]
        for r in range(n):
            if r != i:
                f = m[r][i] / m[i][i]
                m[r] = [x - f * y for x, y in zip(m[r], m[i], strict=True)]
    return [m[i][n] / m[i][i] for i in range(n)]


def least_squares(rows, values):
    n = len(rows[0])
    ata = [[sum(r[i] * r[j] for r in rows) for j in range(n)] for i in range(n)]
    return solve(ata, [sum(r[i] * v for r, v in zip(rows, values, strict=True)) for i in range(n)])


def apply_accel(offset, scale, p):
    return [(v - o) * s for v, o, s in zip(p, offset, scale, strict=True)]


def fit_accel(points):
    """Offset and scale per axis that make every resting reading 1 g long.
    The sensor does not need to stand exactly upright. Needs all six sides."""
    o, s = [0.0] * 3, [1.0] * 3
    for _ in range(20):
        rows, res = [], []
        for p in points:
            c = apply_accel(o, s, p)
            n = math.hypot(*c)
            rows.append([-c[i] * s[i] / n for i in range(3)] + [c[i] * (p[i] - o[i]) / n for i in range(3)])
            res.append(1 - n)
        d = least_squares(rows, res)
        o = [a + b for a, b in zip(o, d[:3], strict=True)]
        s = [a + b for a, b in zip(s, d[3:], strict=True)]
        if max(map(abs, d)) < 1e-9:
            return o, s
    raise ValueError("no stable answer")


def eigen3(a):
    """Eigenvalues and vectors (columns of v) of a symmetric 3x3 matrix, by Jacobi rotations."""
    a = [list(r) for r in a]
    v = [[float(i == j) for j in range(3)] for i in range(3)]
    for _ in range(30):
        for p, q in ((0, 1), (0, 2), (1, 2)):
            if abs(a[p][q]) < 1e-15:
                continue
            t = 0.5 * math.atan2(2 * a[p][q], a[q][q] - a[p][p])
            c, s = math.cos(t), math.sin(t)
            for m in (a, v):
                for k in range(3):
                    x, y = m[k][p], m[k][q]
                    m[k][p], m[k][q] = c * x - s * y, s * x + c * y
            for k in range(3):
                x, y = a[p][k], a[q][k]
                a[p][k], a[q][k] = c * x - s * y, s * x + c * y
    return [a[i][i] for i in range(3)], v


def apply_mag(offset, matrix, p):
    d = [v - o for v, o in zip(p, offset, strict=True)]
    return [sum(matrix[3 * i + j] * d[j] for j in range(3)) for i in range(3)]


def fit_mag(points):
    """Fit an ellipsoid. Returns offset, matrix (9 values) and the relative spread of field strength left."""
    mid = [(max(p[i] for p in points) + min(p[i] for p in points)) / 2 for i in range(3)]
    size = sum(math.dist(p, mid) for p in points) / len(points)
    if size < 0.05:
        raise ValueError("the sensor has not been turned enough")
    pts = [[(p[i] - mid[i]) / size for i in range(3)] for p in points]
    rows = [[x * x, y * y, z * z, 2 * x * y, 2 * x * z, 2 * y * z, 2 * x, 2 * y, 2 * z] for x, y, z in pts]
    a, b, c, d, e, f, g, h, k = least_squares(rows, [1.0] * len(rows))
    shape = [[a, d, e], [d, b, f], [e, f, c]]
    centre = solve(shape, [-g, -h, -k])
    r2 = 1 + sum(shape[i][j] * centre[i] * centre[j] for i in range(3) for j in range(3))
    val, vec = eigen3([[v / r2 for v in r] for r in shape])
    # Real distortion is mild; a very flat ellipsoid means that one direction was hardly visited
    if min(val) <= 0 or max(val) / min(val) > 1.6**2:
        raise ValueError("the sensor has not been turned enough")
    keep = sum(1 / math.sqrt(v) for v in val) / 3  # keep the average field strength
    matrix = [keep * sum(vec[i][n] * math.sqrt(val[n]) * vec[j][n] for n in range(3))
              for i in range(3) for j in range(3)]
    offset = [mid[i] + size * centre[i] for i in range(3)]
    strength = [math.hypot(*apply_mag(offset, matrix, p)) for p in points]
    mean = sum(strength) / len(strength)
    spread = math.sqrt(sum((s / mean - 1) ** 2 for s in strength) / len(strength))
    return offset, matrix, spread


def direction_cell(v):
    """One of 24 about equal parts of the sphere: four on each side of a cube."""
    k = max(range(3), key=lambda i: abs(v[i]))
    p, q = [v[i] for i in range(3) if i != k]
    return k, v[k] > 0, p > 0, q > 0
