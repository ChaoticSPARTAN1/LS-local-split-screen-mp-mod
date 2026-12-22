// SPDX-License-Identifier: GPL-3.0-or-later
// Split screen: the one-line notice of player 2's overlay ("Split screen: Automatic chose Compatibility mode (this
// build of the game cannot do it)") fitted into the room it has. Batch 2's still showed it cut off at the right edge
// of player 2's half: the line was drawn as one line whatever its length. Plain logic in here: no game memory, no
// drawing; the caller gives the font's own measure. tests/lichii/local_notice_fit_test.cpp checks it.
// Credit: ChaoticSPARTAN1.
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace CoopLocalNoticeFit {

/// The width of a piece of text at the size the notice is drawn with (the game's font: HosCoopDraw::text_width).
using Measure = std::function<float(std::string_view)>;

/// The most lines a notice may take (the reason in brackets on a line of its own, and one more for a long reason).
inline constexpr std::size_t kMostLines = 3;
/// The smallest share of its size the text may be drawn at when even kMostLines lines are too wide.
inline constexpr float kLeastScale = 0.6f;

struct Fit {
    std::vector<std::string> lines;   // top to bottom; empty for an empty notice
    float scale = 1.0f;               // the share of the asked size to draw at (1, or down to kLeastScale)
    bool operator==(const Fit&) const = default;
};

/// Breaks `text` at blanks into lines no wider than `room`.
/// Rules, in this order:
///   - it fits: one line, as before (nothing changes for a short notice or a wide view);
///   - it has a reason in brackets (" (") and both halves fit: two lines, the sentence and the reason;
///   - else greedy by words, at most `most` lines; what is left over stays on the last line;
///   - a line still wider than `room` (one long word, or more text than `most` lines hold): `scale` shrinks the
///     whole notice so that its widest line fits, never below kLeastScale (below that it would not be readable: the
///     line then runs over, as before, by as little as it can).
/// Pre: `measure` gives a width that grows with the text and is linear in the size. `room` <= 0 or no measure: the
/// text as one line (the caller has nothing to fit it to).
/// Post: the lines joined by single blanks are `text` with its runs of blanks made one; no line is empty.
inline Fit Wrap(std::string_view text, float room, const Measure& measure, std::size_t most = kMostLines) {
    Fit fit;
    std::vector<std::string_view> words;
    for (std::size_t i = 0; i < text.size();) {
        while (i < text.size() && text[i] == ' ') i++;
        std::size_t j = i;
        while (j < text.size() && text[j] != ' ') j++;
        if (j > i) words.push_back(text.substr(i, j - i));
        i = j;
    }
    if (words.empty()) return fit;
    const auto join = [&](std::size_t from, std::size_t to) {
        std::string s;
        for (std::size_t k = from; k < to; k++) {
            if (k != from) s += ' ';
            s += words[k];
        }
        return s;
    };
    const std::string whole = join(0, words.size());
    if (!(room > 0.0f) || !measure || most <= 1 || measure(whole) <= room) {
        fit.lines.push_back(whole);
        if (room > 0.0f && measure) {
            const float w = measure(whole);
            if (w > room) fit.scale = room / w < kLeastScale ? kLeastScale : room / w;
        }
        return fit;
    }
    // (the reason in brackets on its own line, when that is all it takes)
    std::size_t bracket = words.size();
    for (std::size_t k = 1; k < words.size(); k++)
        if (words[k].front() == '(') {
            bracket = k;
            break;
        }
    if (bracket < words.size() && measure(join(0, bracket)) <= room && measure(join(bracket, words.size())) <= room) {
        fit.lines = {join(0, bracket), join(bracket, words.size())};
        return fit;
    }
    std::size_t from = 0;
    while (from < words.size()) {
        if (fit.lines.size() + 1 == most) {   // (the last line takes what is left)
            fit.lines.push_back(join(from, words.size()));
            break;
        }
        std::size_t to = from + 1;
        while (to < words.size() && measure(join(from, to + 1)) <= room) to++;
        fit.lines.push_back(join(from, to));
        from = to;
    }
    float widest = 0.0f;
    for (const std::string& l : fit.lines) {
        const float w = measure(l);
        if (w > widest) widest = w;
    }
    if (widest > room) fit.scale = room / widest < kLeastScale ? kLeastScale : room / widest;
    return fit;
}

/// Where line `index` of `count` goes: the LAST line stays where the one line was (`y`, the top of that line), the
/// others stack upward, `px * scale * 1.25` apart, so a longer notice grows away from the picture's lower edge.
inline float LineTop(float y, float px, float scale, std::size_t index, std::size_t count) {
    return y - static_cast<float>(count - 1 - (index < count ? index : count - 1)) * px * scale * 1.25f;
}

}  // namespace CoopLocalNoticeFit
