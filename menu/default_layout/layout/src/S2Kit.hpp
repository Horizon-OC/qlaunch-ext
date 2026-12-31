/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include "Frames.hpp"

#include "Json.hpp"
#include "LayoutApi.hpp"
#include <switch.h>

struct MenuHostApi;

/// What every screen needs: its layout file's palette, cursor and picture, and drawing with them.
///
/// Coordinates named *Fb are framebuffer pixels (1280x720). Art is baked at that
/// resolution and the sampler is nearest, so quads must land on whole pixels.
namespace S2Kit {

    constexpr float kPx = 1.5f;           /* design units per framebuffer pixel */
    constexpr float kShadowScale = 0.25f; /* shadows are baked at 4x opacity */
    constexpr int kClipName = 44;
    constexpr int kMaxColors = 48;
    constexpr int kMaxAlphas = 8;
    constexpr int kMaxStops = 72;
    constexpr int kMaxKeys = 16;
    constexpr float kLineHeight = 1.5f; /* em */

    /// Fonts of a picture. UI text uses its size in design units as the font id.
    enum FontId { FontBtn = 1, FontPad = 2, FontHud = 3, FontPlaying = 4, FontUi = 32 };

    struct Rgb { float r, g, b; };

    struct Key { float frame, value, slope; };
    struct Curve { Key keys[kMaxKeys]; int count; };
    struct InOut { Curve in, out; };

    /* Places in the picture; ox, oy: from the element's position, in framebuffer pixels. */
    struct Sprite { char name[20]; u16 x, y, w, h; s16 ox, oy; };
    struct Glyph { u32 cp; u8 font, phase; u16 x; u8 w, h; u16 y; s16 ox, oy; float adv; };

    struct Color { char name[24]; Rgb light, dark, black; }; /* black: dark unless given */
    struct Alpha { char name[24]; float light, dark; };

    /// The part of a layout file that is the same for every screen.
    struct Sheet {
        char image[64], table[64]; /* file names next to the layout */
        Color colors[kMaxColors];
        int colorCount;
        Alpha alphas[kMaxAlphas]; /* AlphaLevelOut*: opacity per theme */
        int alphaCount;
        Rgb stops[kMaxStops]; /* cursor gradient */
        int stopCount;
        float turnSeconds;
        char invalidClip[kClipName], touchClip[kClipName], limitClip[kClipName];

        Sprite *sprites;
        int spriteCount;
        Glyph *glyphs; /* sorted by font, code point, phase */
        int glyphCount;
        int imageW, imageH;
        unsigned char *coverage; /* its pixels, freed once uploaded */
        int slot;                /* texture, or -1 */
        bool uploaded, failureLogged;
        bool ready; /* loaded from its files */
    };

    /* ---- loading ---- */

    /// @brief Read <packDir>/assets/layouts/<screen>.json, its picture and sprite table into an empty sheet.
    /// @param readScreen Reads the screen's own part of the document; false rejects the file.
    bool Load(Sheet &sheet, const char *packDir, const char *screen, bool (*readScreen)(const JxDoc &d));

    /// @brief Parse <packDir>/assets/layouts/<name>.json and hand it to read. Its colours are names of the
    ///        current sheet's palette.
    bool ReadLayout(const char *packDir, const char *name, bool (*read)(const JxDoc &d));

    /// @brief Free what Load allocated and leave the sheet empty.
    void Unload(Sheet &sheet, const MenuHostApi *host);

    float NumAt(const JxDoc &d, int t, float fallback);
    float NumOr(const JxDoc &d, int obj, const char *key, float fallback);
    void StrAt(const JxDoc &d, int t, char *out, unsigned cap);

    /// @brief Text of a key; empty when it is missing.
    void StrOf(const JxDoc &d, int obj, const char *key, char *out, unsigned cap);

    /// @brief Palette index of a colour key; the first colour when it is missing.
    int ColorAt(const JxDoc &d, int obj, const char *key);

    /* ---- animation curves (Hermite keys, in frames) ---- */

    void ReadCurve(const JxDoc &d, int obj, const char *name, Curve &out);
    void ReadInOut(const JxDoc &d, int obj, const char *name, InOut &out);

    /// @brief Value of a curve; without keys it is at its end.
    float Eval(const Curve &c, float frame, float end);
    float LastFrame(const Curve &c);
    bool Running(const Curve &c, float frame);
    float Clamp01(float v);

    /* ---- drawing with the current sheet ---- */

    /// @brief Make a sheet current for all calls below.
    /// @return False when it cannot be drawn.
    bool Begin(Sheet &sheet, const MenuHostApi *host);

    /// @brief Opacity of everything drawn from now on. Begin sets it to 1.
    void SetOpacity(float opacity);
    float Opacity();

    /// @brief Scale everything drawn from now on around a point, in framebuffer pixels. Begin sets it to 1.
    void SetZoom(float scale, float centerX = 0.0f, float centerY = 0.0f);

    /// @brief Squash everything drawn from now on towards a line, in framebuffer pixels. Begin sets it to 1.
    void SetStretch(float scaleY, float centerY = 0.0f);

    /// @brief How much of the screen a fade hides. The host draws its own font above everything else, so that text fades with it.
    void SetVeil(float opacity);

    int Round(float v);
    Rgb Col(int index);
    Rgb Col(const char *name);
    float AlphaLevel(const char *name);
    const Sprite *Find(const char *name);

    void Blit(int x, int y, int w, int h, int tx, int ty, int tw, int th, Rgb c, float a);

    /// @brief Flat rectangle in framebuffer pixels.
    void Fill(int x, int y, int w, int h, Rgb c, float a = 1.0f);

    /// @brief A whole texture, stretched to a rectangle in framebuffer pixels.
    void Picture(int slot, int x, int y, int w, int h, Rgb tint = { 1.0f, 1.0f, 1.0f });

    /// @brief Picture(), turned by so many degrees anticlockwise about a point in framebuffer pixels.
    void PictureTurned(int slot, int x, int y, int w, int h, Rgb tint, float degrees, float pivotX, float pivotY);

    /// @brief Sprite at its baked position plus an offset in framebuffer pixels.
    void Put(const char *name, Rgb c, int dx = 0, int dy = 0, float a = 1.0f);

    /// @brief Nine-slice a (2c+1)-square sprite over a rectangle (framebuffer pixels).
    void Nine(const char *name, int x, int y, int w, int h, Rgb c, float a = 1.0f);
    /// @brief The columns [from, to) of a stretched nine-slice, as a scissor pane leaves of it.
    void NineSpan(const char *name, int x, int y, int w, int h, int from, int to, Rgb c);

    /// @brief Shadow around a rectangle; the sprite carries its own margin.
    void Shadow(const char *name, int radius, int x, int y, int w, int h);

    /// @brief Cursor line (LCmnBtnPartsCursorLine): the line's own coverage tinted by a turning
    /// gradient. Nothing outside the line is touched, so it works on any background.
    /// @param depth How far the rounded line reaches in from each side.
    void CursorLine(const char *name, int x, int y, int w, int h, int depth, bool round = false);

    const Glyph *FindGlyph(int font, unsigned cp, int phase);

    /// @brief Width in design units, or -1 when a glyph is missing.
    float TextWidth(int font, const char *text);

    /// @brief Draw one glyph with its pen snapped to a whole design unit, as stock does.
    /// @param clipL Left clip edge in framebuffer pixels; the glyph is cut there.
    /// @param clipR Right clip edge.
    void DrawGlyph(int font, unsigned cp, float pen, int baseFb, Rgb c, int clipL = -4096, int clipR = 4096);
    void Text(int font, const char *text, float x, int baseFb, Rgb c);

    /// @brief Text centre to baseline, in design units.
    float TextDrop(int size);

    /// @brief UI text; names outside the baked range use the menu font instead.
    void UiText(int size, const char *text, float x, float baseline, Rgb c);

    /// @brief Text box width: whole design units, rounded up.
    float UiWidth(int size, const char *text);

    /// @brief UI text cut at a box and shifted left; it wraps around after a gap.
    /// @param boxWidth Visible width.
    /// @param offset How far the text has scrolled.
    void ScrollText(int size, const char *text, float x, float baseline, float boxWidth, float offset, float gap, Rgb c);

    /// A rectangle in framebuffer pixels.
    struct Box { int x, y, w, h; };

    /// @brief A rectangle in design units with its edges on whole framebuffer pixels.
    Box Snap(float x, float y, float w, float h);

    /// @brief One design unit high line; it covers parts of one or two pixel rows.
    void HLine(float x, float y, float w, Rgb c);
    /// @brief Lines centred on a design point, the block with them.
    void CentredLines(int size, const char *text, float x, float y, Rgb c);
    /// @brief LCmnLoadingIcon: the ring of a size ("load", "loads") at a frame, turning once in turnFrames.
    void Spinner(const char *prefix, float x, float y, float frame, int turnFrames, Rgb c);

    /// @brief One design unit wide line, centred on x.
    void VLine(float x, float y, float h, Rgb c);
    void UiLine(int size, const char *text, float x, float centerY, Rgb c);

    /// @brief UiLine, narrowed to fit a width when it is longer.
    void UiFit(int size, int narrow, const char *text, float x, float centerY, float width, Rgb c);

    /// @brief Text broken at line breaks, and at spaces to fit a width.
    /// @return Its height.
    float Paragraph(int size, const char *text, float x, float y, float width, Rgb c, bool draw, bool centred = false);

    /* ---- parts shared by the screens ---- */

    /// @brief Player number lights; player 1 drives this menu.
    void PlayerLights(float x, float y, Rgb on, Rgb glow, Rgb off);

    /// @brief Icon of the controller in use.
    void Controller(float x, float y, Rgb ink);

    /// @brief One button hint of the footer; hints are placed right to left.
    /// @param right Right edge; moved to the right edge of the next hint.
    /// @param live A tap on it does something now, so it lights under a finger.
    void Hint(float &right, float y, const char *glyph, const char *text, Rgb ink, bool live = true);

    /* The highlight under a finger. A button is a number of its screen's own, from one of these. */
    constexpr unsigned kLitTile = 0x100, kLitApplet = 0x200, kLitAvatar = 0x300, kLitEntry = 0x400, kLitCard = 0x500,
                       kLitArrow = 0x600,
                       kLitHint = 0x10000;

    /// @brief A finger of this frame.
    void Finger(const LayoutTouch &t);
    /// @brief How strongly to lay a button's highlight over it: it was under the finger as it landed.
    /// @param hit Where a finger counts, framebuffer pixels. Ask only for what takes a tap.
    float Lit(unsigned button, const Box &hit);

    /* A finger takes the cursor off the screen, as stock does for every button without KeepCursorOnTouch
     * (only the footer's and HOME's game row have it). The next press of a controller brings it back. */
    bool CursorHidden();
    void ShowCursor();

    /// @brief Play a clip from sfx.json.
    /// @brief A cue of this frame. It sounds at FlushCues(), from where the finger or the cursor is.
    void Play(const char *clip);
    /// @brief Where the cursor is, framebuffer pixels across; the last one drawn counts, until another is.
    void Aim(float x);
    /// @brief Send the frame's cues. Call once the frame is drawn.
    void FlushCues(const MenuHostApi *host);

    /// The cues of stock's kinds of button, "sounds" in common.json. Pairs are [first press, held].
    struct Cues {
        char touch[kClipName], untouch[kClipName], scrollLimit[kClipName];
        char select[2][kClipName], toggle[2][kClipName], radio[2][kClipName];
        char accent[2][kClipName], slider[2][kClipName], user[2][kClipName], slot[2][kClipName];
        char toggleDecide[kClipName], toggleOn[kClipName], toggleOff[kClipName];
        char radioCheck[kClipName], radioUnchanged[kClipName];
        char popupClose[kClipName], popupCloseTouch[kClipName];
        char sliderStart[kClipName], sliderFinish[kClipName];
    };

    void ReadCues(const JxDoc &d);
    /// @brief What a press or a finger lays over a button (stock's Touch and KeyDecide colors), for the theme.
    Rgb Highlight();
    const Cues &Cue();

} /* namespace S2Kit */
