#include "text/window.h"

#include "text/rom_read.h"

namespace evermore {
namespace {

constexpr std::size_t kNameChars = 0x0CB9B9;  // $8C:B9B9

// Tabstopps $7E:2000, wie $8CA17C sie füllt: 15, 31, 47, ... 255. $8CAEC1 nimmt den ersten Stopp >= x + 1.
int tab_stop(int x) {
    for (int k = 0; k < 16; ++k)
        if (16 * k + 15 >= x + 1) return 16 * k + 15;
    return 255;
}

int glyph_of(std::uint8_t c) {
    return c < 0xC0 ? c - 0x20 : c - 0x59;
}

bool is_name_code(std::uint8_t c) {
    return (c >= 0x81 && c <= 0x84) || (c >= 0xA1 && c <= 0xA8);
}

}  // namespace

WindowPattern window_pattern(Bytes rom, std::uint16_t offset) {
    WindowPattern p{};
    const auto b = rom_bytes(rom, kFontBank + offset, p.size());
    std::copy(b.begin(), b.end(), p.begin());
    return p;
}

void text_window_clear(TextWindow& w) {
    const std::size_t n = 16 * static_cast<std::size_t>(w.width) * static_cast<std::size_t>(w.height);
    w.tiles.resize(n);
    for (std::size_t i = 0; i < n; ++i) w.tiles[i] = w.pattern[i & 15];
    w.x = w.margin;
    w.y = w.top;
}

TextWriter::TextWriter(TextWindow& w, const Font& font, std::vector<std::uint8_t> raw,
                       std::array<std::string, 0x30> names)
    : w_(w), font_(font), names_(std::move(names)), src_(std::move(raw)) {
    if (w_.tiles.size() != 16 * static_cast<std::size_t>(w_.width) * static_cast<std::size_t>(w_.height)) {
        const int x = w_.x, y = w_.y;
        text_window_clear(w_);
        w_.x = x;
        w_.y = y;
    }
    line_w_ = w_.width * 8 - 2 * w_.margin;
    w_.flags &= ~kTextDone;
    lu_ = used();
}

void text_blit(TextWindow& w, const Font& font, int g, int x, int y) {
    // $8CA960: Zeile für Zeile, je Glyphenspalte; der 16-Bit-Wert byte << (8 - x & 7) teilt sich auf die
    // Kachelspalte (oberes Byte) und die nächste (unteres Byte). Schatten = Wert >> 1, eine Zeile tiefer.
    if (g < 0 || g >= static_cast<int>(font.glyphs.size())) return;
    const int hp = w.height * 8;
    const int width = font.glyphs[g].width;
    const int shift = x & 7;
    const int col = x >> 3;
    const unsigned f = w.flags;
    auto& b = w.tiles;
    for (int c = 0; c < font.columns; ++c) {
        if (c > 0 && c * 8 >= width) break;
        for (int r = 0; r < font.height; ++r) {
            const unsigned byte = (font.glyphs[g].rows[r] >> (8 - 8 * c)) & 0xFF;
            const unsigned v = (byte << (8 - shift)) & 0xFFFF;
            const unsigned sh = v >> 1;
            for (int part = 0; part < 2; ++part) {
                const int tc = col + c + part;
                if (tc >= w.width) continue;
                const auto gb = static_cast<std::uint8_t>(part ? v & 0xFF : v >> 8);
                const auto sb = static_cast<std::uint8_t>(part ? sh & 0xFF : sh >> 8);
                const std::size_t o = static_cast<std::size_t>(tc) * hp * 2 + static_cast<std::size_t>(y + r) * 2;
                if (o + 1 >= b.size()) continue;
                const bool row_below = o + 3 < b.size();
                if (f & kTextInverted) {  // $8CAAA6: Schatten Farbe 1, Glyphe Farbe 2
                    if (!(f & kTextNoShadow) && row_below) {
                        b[o + 3] &= static_cast<std::uint8_t>(~sb);
                        b[o + 2] |= sb;
                    }
                    b[o] &= static_cast<std::uint8_t>(~gb);
                    b[o + 1] |= gb;
                    continue;
                }
                if (!(f & kTextNoShadow) && row_below) {
                    b[o + 2] &= static_cast<std::uint8_t>(~sb);
                    b[o + 3] |= sb;
                }
                if (f & kTextColor3) {
                    b[o + 1] |= gb;
                    b[o] |= gb;
                } else {
                    b[o + 1] &= static_cast<std::uint8_t>(~gb);
                    b[o] |= gb;
                }
            }
        }
    }
}

void text_newline(TextWindow& w, const Font& font) {
    // $8CA8BC: LDA $0B3D / CLC / ADC Zeilenabstand / ADC y, ohne CLC dazwischen: der Übertrag der ersten Addition
    // geht in die zweite ein (Abstand -1 ergibt +12 statt +11, Lademenü).
    const unsigned first = static_cast<unsigned>(font.height) + (static_cast<unsigned>(w.line_gap) & 0xFFFFu);
    w.x = w.margin;
    w.y = static_cast<std::int16_t>((static_cast<unsigned>(w.y) + first + (first >> 16)) & 0xFFFFu);
}

void TextWriter::draw(std::uint8_t c) {
    // $8CA761 und $8CA8BC.
    if (c == 0) return;
    if (c >= 0x84 && c < 0xC0) {
        switch (c) {
            case 0x8A:
                w_.x += font_.glyphs[0x60].width + w_.spacing;
                break;
            case 0x8B:
                w_.x += font_.glyphs[0x61].width + w_.spacing;
                break;
            case 0x8E:
                w_.flags &= ~kTextNoShadow;
                break;
            case 0x8F:
                w_.flags |= kTextNoShadow;
                break;
            case 0x90:
                w_.flags |= kTextBold;
                break;
            case 0x91:
                w_.flags &= ~kTextBold;
                break;
            case 0x96:
                w_.flags |= kTextSlow;
                break;
            case 0x97:
                w_.flags &= ~kTextSlow;
                break;
            case 0x98:
                w_.flags |= kTextInverted;
                break;
            case 0x99:
                w_.flags &= ~kTextInverted;
                break;
            default:
                break;
        }
        return;
    }
    const int code = c >= 0xC0 ? c - 0x39 : c;
    if (code == 0x0A) {
        text_newline(w_, font_);
    } else if (code == 0x09) {
        w_.x = tab_stop(w_.x - w_.margin) + w_.margin;
    } else if (code == 0x20) {
        w_.x += w_.space;
    } else {
        const int g = code - 0x20;
        if (g < 0 || g >= kFontGlyphs) return;
        const int remaining = w_.width * 8 - w_.margin - w_.x;
        int width = font_.glyphs[g].width;
        if (width < remaining) {
            text_blit(w_, font_, g, w_.x, w_.y);
            if (w_.flags & kTextBold) {
                text_blit(w_, font_, g, w_.x + 1, w_.y);
                ++width;
            }
        }
        w_.x += width + w_.spacing;
    }
}

int TextWriter::measure_word() {
    // $8CA1D9: nächstes Wort messen, ohne die Leseposition zu bewegen. pending_ bleibt vom vorigen Wort stehen.
    int word = 0;
    std::size_t i = pos_;
    for (;;) {
        const std::uint8_t c = at(i++);
        if (c == 0 || c == 0x0A) break;
        if (c >= 0x80 && c < 0xC0) {
            if (c == 0x80) {
                i += 2;
                continue;
            }
            if (c == 0x8A) {
                word += font_.glyphs[0x60].width + w_.spacing + ((w_.flags & kTextBold) ? 1 : 0);
                continue;
            }
            if (c == 0x8B) {
                word += font_.glyphs[0x61].width + w_.spacing;
                continue;
            }
            break;
        }
        if (c == 0x20) {
            pending_ += w_.space + w_.spacing;
            break;
        }
        if (c == 0x09) {
            pending_ += tab_stop(lu_) - lu_;
            break;
        }
        word += pending_;
        pending_ = 0;
        const int g = glyph_of(c);
        if (g >= 0 && g < kFontGlyphs) word += font_.glyphs[g].width;
        word += w_.spacing;
    }
    return word;
}

TextWriter::Copy TextWriter::copy_word() {
    // $8CA313: Wort samt folgendem Leerzeichen in den Zeilenpuffer kopieren.
    for (;;) {
        const std::uint8_t c = at(pos_++);
        if (c >= 0x80 && c < 0xC0) {
            if (c == 0x80) {
                line_.insert(line_.end(), {0x80, at(pos_), at(pos_ + 1)});
                pos_ += 2;
                continue;
            }
            if (is_name_code(c)) {
                stack_.push_back({src_, pos_});
                const std::string text = c == 0x83 ? "player 3" : c == 0x84 ? "player 4" : names_[c - 0x80];
                src_.assign(text.begin(), text.end());
                src_.push_back(0);
                pos_ = 0;
                return Copy::Resume;  // vom Namen aus weiter messen
            }
            switch (c) {
                case 0x86:
                case 0x87:
                    line_.push_back(c);
                    return Copy::LineDone;
                case 0x92:
                    w_.flags = (w_.flags & ~kTextRight) | kTextCenter;
                    return Copy::Resume;
                case 0x93:
                    w_.flags &= ~(kTextCenter | kTextRight);
                    return Copy::Resume;
                case 0x94:
                    w_.flags = (w_.flags & ~kTextCenter) | kTextRight;
                    return Copy::Resume;
                case 0x96:
                case 0x97:
                    line_.push_back(c);
                    return Copy::Resume;
                case 0x88:
                case 0x89:
                case 0x95:
                    // Das Spiel bleibt hier im Setzer hängen; ohne Ausnahme im Spieltakt endet der Text an dieser
                    // Stelle (kein Text der Europa-ROM enthält diese Codes, tests/test_text.cpp).
                    w_.flags |= kTextDone;
                    return Copy::LineDone;
                default:
                    line_.push_back(c);
                    continue;
            }
        }
        if (c == 0x0A) return Copy::LineDone;
        if (c == 0) {
            if (!stack_.empty()) {
                src_ = std::move(stack_.back().src);
                pos_ = stack_.back().pos;
                stack_.pop_back();
                return Copy::Resume;
            }
            w_.flags |= kTextDone;
            return Copy::LineDone;
        }
        line_.push_back(c);
        if (c == 0x20) return Copy::WordDone;
    }
}

bool TextWriter::measure_and_copy() {
    if (clear_on_resume_) {
        clear_on_resume_ = false;
        text_window_clear(w_);
        lu_ = used();
        pending_ = 0;
    }
    const int word = measure_word();
    // $8CA2F0: passt das Wort noch in die Zeile?
    const int total = word + lu_;
    if (total <= line_w_)
        lu_ = total;
    else if (w_.flags & kTextNoWrap)
        lu_ = static_cast<int>(w_.flags);  // das Spiel speichert hier A
    else if (word >= line_w_)
        lu_ = word;
    else
        return true;  // umbrechen: die Zeile ist fertig
    return copy_word() == Copy::LineDone;
}

bool TextWriter::render_line(TextStop& stop) {
    // $8CA529: Zeile zeichnen; Halte unterbrechen sie.
    while (k_ < line_.size()) {
        const std::uint8_t c = line_[k_++];
        if (c == 0x80) {
            k_ += 2;  // Pause $8CA5D1, Dauer text_pause_frames
        } else if (c == 0x85) {
            stop = TextStop::Wait85;
            return true;
        } else if (c == 0x86 || c == 0x87) {
            line_.clear();
            clear_on_resume_ = true;
            phase_ = Phase::Measure;
            stop = c == 0x86 ? TextStop::Page86 : TextStop::Clear87;
            return true;
        } else {
            draw(c);
        }
    }
    line_.clear();
    phase_ = Phase::AfterLine;
    return false;
}

bool TextWriter::after_line(TextStop& stop) {
    // $8CA6F8
    if (w_.flags & kTextDone) {
        phase_ = Phase::Done;
        stop = TextStop::End;
        return true;
    }
    w_.x = w_.margin;
    w_.y += font_.height + w_.line_gap;
    lu_ = used();
    pending_ = 0;
    phase_ = Phase::Measure;
    if (w_.height * 8 - font_.height < w_.y) {
        w_.y = w_.top;
        clear_on_resume_ = true;
        stop = TextStop::Full;
        return true;
    }
    return false;
}

TextStop TextWriter::next() {
    TextStop stop = TextStop::End;
    for (;;) {
        switch (phase_) {
            case Phase::Done:
                return TextStop::End;
            case Phase::Measure:
                if (!measure_and_copy()) break;
                if (w_.flags & kTextCenter)
                    w_.x = (line_w_ - lu_) >> 1;
                else if (w_.flags & kTextRight)
                    w_.x = w_.width * 8 - lu_ - w_.margin;
                k_ = 0;
                phase_ = Phase::Render;
                break;
            case Phase::Render:
                if (render_line(stop)) return stop;
                break;
            case Phase::AfterLine:
                if (after_line(stop)) return stop;
                break;
        }
    }
}

TextStop TextWriter::run(int stops) {
    TextStop s = TextStop::End;
    for (int n = 0; n < stops; ++n) {
        s = next();
        if (s == TextStop::End) break;
    }
    return s;
}

TextStop text_draw(TextWindow& w, const Font& font, const std::vector<std::uint8_t>& raw, int stops) {
    TextWriter tw(w, font, raw);
    return tw.run(stops);
}

void text_draw_grid(TextWindow& w, const Font& font, std::span<const std::uint8_t> codes, int cols) {
    if (cols <= 0) return;
    const int line_w = w.width * 8 - 2 * w.margin;  // $0E
    const int cell_w = line_w / cols;               // $32
    const int cell_h = (w.height * 8 - w.top) / 4;  // $34
    w.x = cell_w / 2 + w.margin;
    w.y = w.top;
    for (std::uint8_t c : codes) {
        if (c == 0) break;
        const int g = glyph_of(c);
        if (g < 0 || g >= kFontGlyphs) continue;
        const int half = font.glyphs[g].width >> 1;
        if (w.x + half - w.margin >= line_w) {
            w.x = cell_w / 2 + w.margin;
            w.y += cell_h;
        }
        // Der Raster ruft den Zeichner $8CA960 direkt: ohne Abstand, Fettdruck oder Steuercodes.
        text_blit(w, font, g, w.x - half, w.y);
        w.x += cell_w;
    }
}

std::vector<std::uint8_t> name_chars(Bytes rom) {
    return rom_cstr(rom, kNameChars);
}

}  // namespace evermore
