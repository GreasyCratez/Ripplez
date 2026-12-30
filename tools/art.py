"""art.py - the print on Ripplez, drawn from code: our own pond skater seen from above and the dimples it has left on the
water behind it, each a step further back and fainter (the taps). Flat page pixels. MIT, (c) 2026 GreasyCratez."""


def skater(d, x, y, s, ink, width=2.4):
    """Head to the right. Box about 150 x 100 at s = 1; x, y = the middle of the body."""
    P = lambda u, v: (x + u * s, y + v * s)  # noqa: E731
    w = max(1, int(round(width * s)))
    d.ellipse([x - 31 * s, y - 5.5 * s, x + 25 * s, y + 5.5 * s], fill=ink)                    # the long body
    d.ellipse([x + 22 * s, y - 7 * s, x + 36 * s, y + 7 * s], fill=ink)                        # head
    for side in (-1, 1):
        d.line([P(33, 3 * side), P(46, 10 * side), P(58, 9 * side)], fill=ink, width=max(1, w - 1), joint="curve")    # feelers
        d.line([P(16, 4 * side), P(30, 20 * side), P(45, 24 * side)], fill=ink, width=w, joint="curve")               # short front legs
        for knee, foot in (((12, 34), (52, 46)), ((-30, 30), (-66, 44))):                      # the long rowing legs
            d.line([P(2 if knee[0] > 0 else -10, 4 * side), P(knee[0], knee[1] * side), P(foot[0], foot[1] * side)], fill=ink, width=w, joint="curve")
            fx, fy = P(foot[0], foot[1] * side)
            d.ellipse([fx - 8 * s, fy - 4 * s, fx + 8 * s, fy + 4 * s], outline=ink, width=max(1, int(round(1.6 * s))))   # a dimple under each long foot


def trail(d, x, y, length, ink, count=6, spread=30):
    """The dimples left behind, leftwards from x: pairs, smaller and fainter the further back."""
    for k in range(count):
        u = (k + 1) / count
        cx = x - length * (u ** 1.15)
        g = 1 - .72 * u
        for side in (-1, 1):
            cy = y + side * spread * (.55 + .45 * g) + (3 if k % 2 else -3)
            d.ellipse([cx - 9 * g, cy - 4.4 * g, cx + 9 * g, cy + 4.4 * g], fill=ink[:3] + (int(255 * (.35 + .65 * g)),))
