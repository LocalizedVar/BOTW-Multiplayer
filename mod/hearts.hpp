#pragma once
// Another player's hearts, small, in quarters as the game has them. Its own ones are pictures a mod can't get at.
#include "ui/draw.hpp"
#include "ui/text_util.hpp"
#include "ui/widgets.hpp"

namespace hearts {

constexpr int kInARow = 10;                                // with more it is one heart and a number: 16 players have to fit into one picture

inline void One(ui::Canvas& c, float x, float y, float size, ui::Color color) {        // two round halves and a point; x, y: the middle
    const float r = size * 0.29f;
    for (int side = -1; side <= 1; side += 2) c.Sprite(ui::kDisc, x + static_cast<float>(side) * r * 0.85f - r, y - r * 1.35f, 2 * r, 2 * r, color);
    c.Diamond(x, y + size * 0.06f, size * 0.52f, color);
}

inline float Height(float size) { return size * 1.25f; }

// `x`: the middle, `y`: the top.
inline void Draw(ui::Canvas& c, float x, float y, float size, int life, int most) {
    constexpr ui::Color kFull{0.93f, 0.16f, 0.20f, 1}, kEmpty{0.10f, 0.05f, 0.06f, 0.75f}, kMore{1.00f, 0.80f, 0.20f, 1};     // more: than he usually has
    const int all = (most > life ? most : life) + 3, places = all / 4;
    y += size * 0.62f;
    if (places > kInARow) {
        const auto text = ui::Str<16>().Num((life + 3) / 4).Ch('/').Num(most / 4);
        const float w = c.Width(c.fonts->body, text.s, size * 1.3f) + size * 1.3f, left = x - w * 0.5f;
        One(c, left + size * 0.5f, y, size, life ? kFull : kEmpty);
        c.Text(c.fonts->body, left + size * 1.3f, y - size * 0.66f, size * 1.3f, text.s, ui::Pal::kText);
        return;
    }
    const float step = size * 1.12f;
    x -= step * static_cast<float>(places - 1) * 0.5f;
    for (int i = 0; i < places; ++i, x += step) {
        const int here = life - 4 * i, quarters = here > 4 ? 4 : here;
        One(c, x, y, size, kEmpty);
        if (quarters > 0) One(c, x, y, size * (0.4f + 0.15f * static_cast<float>(quarters)), 4 * i < most ? kFull : kMore);
    }
}

}  // namespace hearts
