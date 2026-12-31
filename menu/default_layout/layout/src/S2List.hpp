/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */
#pragma once

#include "Json.hpp"
#include "LayoutApi.hpp"
#include "S2Kit.hpp"
#include "S2Motion.hpp"
#include <switch.h>

/// How every list of the settings scrolls: where it goes after the cursor, a held direction and a finger.
/// The values are "scroll" in common.json.
namespace S2List {

    struct Config { float margin, lockShare, glideStep; };
    inline Config s_config = { 64.0f, 0.25f, 32.0f };

    void Read(const JxDoc &d);

    inline float Within(float at, float max) { return at < 0.0f ? 0.0f : at > max ? max : at; }

    /// @return Where the list goes so that [top, top + h) is clear of its edges. A finger only scrolls to what
    ///         is not all in view.
    inline float Follow(float at, float top, float h, float view, float max, bool touch)
    {
        return Within(S2Motion::Lock(at, top, h, view, touch ? 0.0f : view * s_config.lockShare), max);
    }

    /// Where a row is, from the top of the unscrolled list.
    struct Span { float y, h; };

    /* The stock scroller under a held direction (SettingApplet 0x7100af1d90, 0x7100af2d20). A press jumps to the
       next button. Once the direction repeats, a point moves down the view each frame: the cursor takes a button
       when the point reaches it, and the list follows the point once it leaves the lock area. So what takes no
       cursor is scrolled past at the same speed. */
    struct Glide {
        int dir = 0;          /* -1 or 1 while it glides */
        float pointer = 0.0f; /* from the top of the view */
        bool ended = false;   /* the end has been reported for this hold */

        void Stop() { dir = 0; }

        /// @brief One frame of input. Call it every frame the list takes directions.
        /// @param current The row with the cursor, or -1.
        /// @param next next(from, dir): the next row that takes the cursor, or -1.
        /// @param span span(row): where it is.
        /// @param moved The row that took the cursor this frame, or -1.
        /// @param limit -1 or 1 on the frame the hold reaches an end.
        /// @return True while it glides: the directions are spoken for.
        template <typename Next, typename At>
        bool Run(int current, unsigned long long down, unsigned long long held, unsigned long long moves, float &scroll,
                 const S2Motion::Motion &motion, float view, float max, Next next, At span, int &moved, int &limit)
        {
            const unsigned long long upDown = HidNpadButton_AnyUp | HidNpadButton_AnyDown;
            const int way = held & HidNpadButton_AnyUp ? -1 : held & HidNpadButton_AnyDown ? 1 : 0;
            moved = -1;
            limit = 0;
            if (way != dir || (down & upDown)) {
                dir = 0;
            }
            /* The first repeat of a direction starts it, and it takes over from the repeats. */
            if (current >= 0 && way != 0 && dir == 0 && (moves & ~down & upDown)) {
                dir = way;
                ended = false;
                Start(span(current), motion.frame < motion.frames ? motion.to : scroll, view, max);
            }
            if (dir == 0 || current < 0) {
                return false;
            }
            if (motion.frame < motion.frames) {
                return true;
            }
            const float step = s_config.glideStep * FrameClock::Step(), edge = view * s_config.lockShare;
            const bool end = dir < 0 ? scroll <= 0.0f : scroll >= max;
            const int to = next(current, dir);
            pointer += (float)dir * step;
            if (to >= 0) {
                const Span at = span(to);
                const float top = at.y - scroll, bottom = top + at.h;
                if (dir < 0 ? pointer <= bottom && top >= -step : pointer >= top && bottom <= view + step) {
                    moved = to;
                }
            } else if (end) {
                pointer = Within(pointer, view);
                if (!ended) {
                    ended = true;
                    limit = dir;
                }
                return true;
            }
            pointer = Within(pointer, view);
            if (end) {
                return true;
            }
            if (dir < 0 && pointer < edge) {
                pointer = edge;
                scroll = Within(scroll - step, max);
            } else if (dir > 0 && pointer > view - edge) {
                pointer = view - edge;
                scroll = Within(scroll + step, max);
            }
            return true;
        }

    private:
        /// @brief Put the point on the row with the cursor, or at the lock area's edge it lies past.
        void Start(const Span &row, float at, float view, float max)
        {
            const float edge = view * s_config.lockShare;
            float p = row.y + row.h * 0.5f - at;
            if (dir < 0 && at > 0.0f && p < edge) {
                p = edge;
            } else if (dir > 0 && at < max && p > view - edge) {
                p = view - edge;
            }
            pointer = Within(p, view);
        }
    };

    /* A finger on a list, as stock reads it (0x71009ac2a0, 0x71009ac4c0, 0x71009ac7e0). It drags once it is 20
       from where it came down, and only on a list that scrolls: the list then moves by each frame's travel, so it
       does not jump by those 20. It never goes past an end. On the lift it runs on from the travel over the last
       five positions, the ring primed with where the finger came down. */
    struct Drag {
        bool touching = false, dragged = false;
        bool limited = false; /* this finger has run into an end */
        int finger = 0, newest = 0;
        float downY = 0.0f, samples[S2Motion::kTouchSamples] = {};
        float unsampled = 0.0f; /* frames since the last sample: a fling is read from 60 Hz ones */
        float fingerY = 0.0f;   /* where the finger was last loop */

        void Reset() { touching = dragged = false; }

        static void Bump() { S2Kit::Play(S2Kit::Cue().scrollLimit); }

        /// @return The finger that came down this frame and is now followed, or NULL. It stops a moving list.
        const LayoutTouch *Begin(const LayoutTouch *touches, int touchCount, S2Motion::Motion &motion)
        {
            for (int i = 0; touches && i < touchCount; i++) {
                if (touches[i].phase == kLayoutTouchDown && !touching) {
                    touching = true;
                    dragged = limited = false;
                    finger = touches[i].fingerId;
                    downY = touches[i].y;
                    newest = 0;
                    unsampled = 0.0f;
                    fingerY = downY;
                    for (float &sample : samples) {
                        sample = downY;
                    }
                    motion.frames = 0;
                    return &touches[i];
                }
            }
            return NULL;
        }

        /// @brief Scroll with the finger.
        /// @param scrolls False while the finger does something else, so that the list stays.
        /// @return True on the frame it lifts.
        bool Follow(const LayoutTouch *touches, int touchCount, float &scroll, S2Motion::Motion &motion, float max,
                    bool scrolls = true)
        {
            if (!touching) {
                return false;
            }
            const LayoutTouch *t = NULL;
            for (int i = 0; touches && i < touchCount; i++) {
                t = touches[i].fingerId == finger ? &touches[i] : t;
            }
            const bool moves = scrolls && max > 0.0f;
            if (t && t->phase != kLayoutTouchUp) {
                const float last = fingerY;
                fingerY = t->y;
                dragged = dragged || (moves && fabsf(last - downY) >= S2Motion::kDragStart);
                if (dragged) {
                    const float to = scroll + last - t->y;
                    if (!limited && (to < 0.0f || to > max)) {
                        limited = true;
                        Bump();
                    }
                    scroll = Within(to, max);
                }
                for (unsampled += FrameClock::Step(); unsampled > 0.999f; unsampled -= 1.0f) {
                    newest = (newest + 1) % S2Motion::kTouchSamples;
                    samples[newest] = t->y;
                }
                return false;
            }
            const float travel = samples[newest] - samples[(newest + 1) % S2Motion::kTouchSamples];
            if (moves && (dragged || fabsf(travel) >= S2Motion::kFlingStart)) {
                const float to = scroll - S2Motion::Fling(travel);
                /* At an end and thrown further past it, there is nowhere to go. */
                if (!(scroll <= 0.0f && to < 0.0f) && !(scroll >= max && to > max)) {
                    S2Motion::Start(motion, scroll, to, S2Motion::kFlingFrames, S2Motion::EaseOut);
                    motion.lo = 0.0f;
                    motion.hi = max;
                    motion.bump = limited ? nullptr : &Bump;
                }
            }
            touching = false;
            return true;
        }
    };

} /* namespace S2List */
