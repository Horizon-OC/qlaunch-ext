/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "tzif.hpp"
#include <string.h>

namespace tzif {
namespace {

    constexpr size_t kHeader = 44;
    constexpr int64_t kDay = 86400;

    uint32_t U32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
    int64_t S64(const uint8_t *p) { return (int64_t)((uint64_t)U32(p) << 32 | U32(p + 4)); }

    struct Block {
        uint32_t isut, isstd, leap, times, types, chars;
        const uint8_t *body;
        size_t length;
    };

    bool ReadBlock(const uint8_t *p, const uint8_t *end, int width, Block *b)
    {
        if ((size_t)(end - p) < kHeader || memcmp(p, "TZif", 4) != 0)
            return false;
        b->isut = U32(p + 20);
        b->isstd = U32(p + 24);
        b->leap = U32(p + 28);
        b->times = U32(p + 32);
        b->types = U32(p + 36);
        b->chars = U32(p + 40);
        /* Far below what would overflow the sum. */
        if (b->times > 100000 || b->types > 1000 || b->chars > 10000 || b->leap > 1000 || b->isut > 1000 || b->isstd > 1000)
            return false;
        b->body = p + kHeader;
        b->length = (size_t)b->times * (width + 1) + (size_t)b->types * 6 + b->chars
                    + (size_t)b->leap * (width + 4) + b->isstd + b->isut;
        return b->length <= (size_t)(end - b->body);
    }

    /* ---- the rule after the last transition: a POSIX TZ string ---- */

    struct Text {
        const char *p, *end;
        char Peek() const { return p < end ? *p : 0; }
        bool Take(char c)
        {
            if (Peek() != c)
                return false;
            p++;
            return true;
        }
    };

    bool Name(Text &t)
    {
        if (t.Take('<')) {
            while (t.Peek() && t.Peek() != '>')
                t.p++;
            return t.Take('>');
        }
        const char *from = t.p;
        while ((t.Peek() >= 'A' && t.Peek() <= 'Z') || (t.Peek() >= 'a' && t.Peek() <= 'z'))
            t.p++;
        return t.p > from;
    }

    bool Number(Text &t, int *out)
    {
        const char *from = t.p;
        int n = 0;
        while (t.Peek() >= '0' && t.Peek() <= '9' && n < 1000)
            n = n * 10 + (*t.p++ - '0');
        *out = n;
        return t.p > from;
    }

    /* [+-]h[:mm[:ss]], in seconds. */
    bool Duration(Text &t, int *out)
    {
        const int sign = t.Take('-') ? -1 : (t.Take('+'), 1);
        int h = 0, m = 0, s = 0;
        if (!Number(t, &h))
            return false;
        if (t.Take(':') && !Number(t, &m))
            return false;
        if (t.Take(':') && !Number(t, &s))
            return false;
        *out = sign * (h * 3600 + m * 60 + s);
        return true;
    }

    /* Days from 1970-01-01 to a date of the Gregorian calendar. */
    int64_t Days(int year, int month, int day)
    {
        year -= month <= 2;
        const int era = (year >= 0 ? year : year - 399) / 400;
        const unsigned of = (unsigned)(year - era * 400);
        const unsigned yearDay = (153u * (unsigned)(month + (month > 2 ? -3 : 9)) + 2) / 5 + (unsigned)day - 1;
        return (int64_t)era * 146097 + of * 365 + of / 4 - of / 100 + yearDay - 719468;
    }

    bool Leap(int year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

    struct Change { char form; int month, week, day, time; };

    bool ReadChange(Text &t, Change *c)
    {
        c->time = 2 * 3600;
        if (t.Take('M')) {
            c->form = 'M';
            if (!Number(t, &c->month) || !t.Take('.') || !Number(t, &c->week) || !t.Take('.') || !Number(t, &c->day))
                return false;
            if (c->month < 1 || c->month > 12 || c->week < 1 || c->week > 5 || c->day > 6)
                return false;
        } else {
            c->form = t.Take('J') ? 'J' : 'N';
            if (!Number(t, &c->day))
                return false;
        }
        return !t.Take('/') || Duration(t, &c->time);
    }

    /* When a change happens in a year, as local seconds since 1970. */
    int64_t At(const Change &c, int year)
    {
        int64_t day;
        if (c.form == 'M') {
            const int64_t first = Days(year, c.month, 1);
            const int weekday = (int)(((first + 4) % 7 + 7) % 7); /* 1970-01-01 was a Thursday */
            int date = 1 + (c.day - weekday + 7) % 7 + (c.week - 1) * 7;
            const int length = (int)((c.month == 12 ? Days(year + 1, 1, 1) : Days(year, c.month + 1, 1)) - first);
            while (date > length) /* week 5: the last one */
                date -= 7;
            day = first + date - 1;
        } else {
            /* J counts 1 to 365 and never names 29 February. */
            const int n = c.form == 'J' ? c.day - 1 + (c.day >= 60 && Leap(year) ? 1 : 0) : c.day;
            day = Days(year, 1, 1) + n;
        }
        return day * kDay + c.time;
    }

    bool FromRule(const char *p, const char *end, int64_t time, int32_t *offset)
    {
        Text t{p, end};
        int standard = 0;
        if (!Name(t) || !Duration(t, &standard))
            return false;
        standard = -standard; /* written as what to add to local time to get UTC */
        if (!t.Peek()) {
            *offset = standard;
            return true;
        }
        int daylight = standard + 3600, written = 0;
        if (!Name(t))
            return false;
        if (t.Peek() && t.Peek() != ',') {
            if (!Duration(t, &written))
                return false;
            daylight = -written;
        }
        Change start{}, stop{};
        if (!t.Take(',') || !ReadChange(t, &start) || !t.Take(',') || !ReadChange(t, &stop))
            return false;

        const int64_t local = time + standard;
        int year = 1970 + (int)(local / (kDay * 366));
        while (Days(year + 1, 1, 1) * kDay <= local)
            year++;
        while (Days(year, 1, 1) * kDay > local)
            year--;
        /* Each change is given in the time in force before it. */
        const int64_t from = At(start, year) - standard, to = At(stop, year) - daylight;
        const bool summer = from <= to ? time >= from && time < to : time >= from || time < to;
        *offset = summer ? daylight : standard;
        return true;
    }

} // namespace

bool Offset(const uint8_t *data, size_t size, int64_t time, int32_t *offset)
{
    const uint8_t *end = data + size;
    Block b{};
    if (!ReadBlock(data, end, 4, &b))
        return false;
    int width = 4;
    if (data[4] >= '2') {
        Block wide{};
        /* A standard file has a second header here; Nintendo's have one, with 8 byte times. */
        if (!ReadBlock(b.body + b.length, end, 8, &wide) && !ReadBlock(data, end, 8, &wide))
            return false;
        b = wide;
        width = 8;
    }
    if (b.types == 0)
        return false;
    const uint8_t *times = b.body, *index = times + (size_t)b.times * width, *types = index + b.times;

    uint32_t n = 0; /* transitions at or before the time */
    while (n < b.times) {
        const uint8_t *p = times + (size_t)n * width;
        const int64_t at = width == 8 ? S64(p) : (int32_t)U32(p);
        if (at > time)
            break;
        n++;
    }
    if (n == b.times && width == 8) {
        const char *rule = (const char *)(b.body + b.length);
        const char *stop = (const char *)end;
        if (rule < stop && *rule == '\n') {
            const char *close = ++rule;
            while (close < stop && *close != '\n')
                close++;
            if (close > rule && FromRule(rule, close, time, offset))
                return true;
        }
    }
    const uint32_t type = n ? index[n - 1] : 0;
    if (type >= b.types)
        return false;
    *offset = (int32_t)U32(types + (size_t)type * 6);
    return true;
}

} // namespace tzif
