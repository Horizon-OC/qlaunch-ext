/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "legal.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <shared/logging.hpp>

namespace legal {

    namespace {

        constexpr u64 kEulaData = 0x010000000000080Cull;
        constexpr size_t kMaxArchiveText = 256 * 1024;

        u32 Be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
        u32 Le32(const u8 *p) { return (u32)p[3] << 24 | (u32)p[2] << 16 | (u32)p[1] << 8 | p[0]; }
        u16 Le16(const u8 *p) { return (u16)(p[1] << 8 | p[0]); }

        /// @return The unpacked data (to be freed), or NULL.
        u8 *Yaz0(const u8 *in, size_t len, size_t &outLen)
        {
            if (len < 16 || memcmp(in, "Yaz0", 4) != 0)
                return nullptr;
            outLen = Be32(in + 4);
            if (outLen == 0 || outLen > kMaxArchiveText)
                return nullptr;
            u8 *out = (u8 *)malloc(outLen);
            size_t i = 16, n = 0;
            u32 bits = 0, mask = 0;
            while (out && n < outLen) {
                if (!mask) {
                    if (i >= len)
                        break;
                    bits = in[i++];
                    mask = 0x80;
                }
                if (bits & mask) {
                    if (i >= len)
                        break;
                    out[n++] = in[i++];
                } else {
                    if (i + 2 > len)
                        break;
                    const u32 a = in[i], b = in[i + 1];
                    i += 2;
                    const size_t back = (((a & 0x0F) << 8) | b) + 1;
                    size_t count = a >> 4;
                    if (!count) {
                        if (i >= len)
                            break;
                        count = (size_t)in[i++] + 0x12;
                    } else {
                        count += 2;
                    }
                    if (back > n)
                        break;
                    for (; count && n < outLen; count--, n++)
                        out[n] = out[n - back];
                }
                mask >>= 1;
            }
            if (out && n != outLen) {
                free(out);
                return nullptr;
            }
            return out;
        }

        /// @brief A section of a MSBT file by its four letters.
        const u8 *Section(const u8 *d, size_t len, const char *name, size_t &size)
        {
            for (size_t p = 0x20; p + 16 <= len;) {
                size = Le32(d + p + 4);
                if (size > len - p - 16)
                    break;
                if (memcmp(d + p, name, 4) == 0)
                    return d + p + 16;
                p += 16 + ((size + 15) & ~(size_t)15);
            }
            return nullptr;
        }

        /// @return The number of the message with a label, or -1.
        int Index(const u8 *lbl, size_t size, const char *label)
        {
            const size_t want = strlen(label);
            const u32 groups = size >= 4 ? Le32(lbl) : 0;
            for (u32 g = 0; g < groups && 12 + 8 * (size_t)g <= size; g++) {
                const u32 count = Le32(lbl + 4 + 8 * g);
                size_t at = Le32(lbl + 8 + 8 * g);
                for (u32 i = 0; i < count && at < size; i++) {
                    const size_t n = lbl[at];
                    if (at + 5 + n > size)
                        break;
                    if (n == want && memcmp(lbl + at + 1, label, n) == 0)
                        return (int)Le32(lbl + at + 1 + n);
                    at += 5 + n;
                }
            }
            return -1;
        }

        /// @brief A message as UTF-8, without its control tags.
        /// @return Its length, or -1.
        int Message(const u8 *d, size_t len, const char *label, char *out, unsigned cap)
        {
            size_t lblSize = 0, txtSize = 0;
            if (len < 0x20 || memcmp(d, "MsgStdBn", 8) != 0)
                return -1;
            const u8 *lbl = Section(d, len, "LBL1", lblSize), *txt = Section(d, len, "TXT2", txtSize);
            const int index = lbl ? Index(lbl, lblSize, label) : -1;
            if (index < 0 || !txt || txtSize < 4 || (u32)index >= Le32(txt) || 8 + 4 * (size_t)index > txtSize)
                return -1;
            const size_t end = (u32)index + 1 < Le32(txt) && 12 + 4 * (size_t)index <= txtSize ? Le32(txt + 8 + 4 * index) : txtSize;
            size_t p = Le32(txt + 4 + 4 * index);
            unsigned n = 0;
            if (d[0x0C] == 0) { /* stored as UTF-8: only the tags, still of 16 bit fields, come out */
                while (p < end && end <= txtSize && txt[p] != 0 && n + 1 < cap) {
                    if (txt[p] == 0x0E) {
                        if (p + 7 > end)
                            break;
                        p += 7 + Le16(txt + p + 5);
                    } else if (txt[p] == 0x0F) {
                        p += 5;
                    } else {
                        out[n++] = (char)txt[p++];
                    }
                }
                out[n] = 0;
                return (int)n;
            }
            while (p + 2 <= end && end <= txtSize) {
                u32 c = Le16(txt + p);
                p += 2;
                if (c == 0)
                    break;
                if (c == 0x0E) { /* group, type, length, data */
                    if (p + 6 > end)
                        break;
                    p += 6 + Le16(txt + p + 4);
                    continue;
                }
                if (c == 0x0F) { /* group, type */
                    p += 4;
                    continue;
                }
                if (c >= 0xD800 && c < 0xDC00 && p + 2 <= end) {
                    c = 0x10000 + ((c - 0xD800) << 10) + (Le16(txt + p) - 0xDC00);
                    p += 2;
                }
                if (n + 5 > cap)
                    break;
                if (c < 0x80) {
                    out[n++] = (char)c;
                } else if (c < 0x800) {
                    out[n++] = (char)(0xC0 | c >> 6);
                    out[n++] = (char)(0x80 | (c & 0x3F));
                } else if (c < 0x10000) {
                    out[n++] = (char)(0xE0 | c >> 12);
                    out[n++] = (char)(0x80 | (c >> 6 & 0x3F));
                    out[n++] = (char)(0x80 | (c & 0x3F));
                } else {
                    out[n++] = (char)(0xF0 | c >> 18);
                    out[n++] = (char)(0x80 | (c >> 12 & 0x3F));
                    out[n++] = (char)(0x80 | (c >> 6 & 0x3F));
                    out[n++] = (char)(0x80 | (c & 0x3F));
                }
            }
            out[n] = 0;
            return (int)n;
        }

        /// @brief The folder of the archive for this console's region and language.
        const char *EulaFolder(SetRegion &region)
        {
            u64 code = 0;
            SetLanguage language = SetLanguage_ENUS;
            region = SetRegion_USA;
            if (R_SUCCEEDED(setInitialize())) {
                if (R_SUCCEEDED(setGetSystemLanguage(&code)))
                    setMakeLanguage(code, &language);
                setGetRegionCode(&region);
                setExit();
            }
            const bool fr = language == SetLanguage_FR || language == SetLanguage_FRCA;
            const bool es = language == SetLanguage_ES || language == SetLanguage_ES419;
            const bool pt = language == SetLanguage_PT || language == SetLanguage_PTBR;
            switch (region) {
            case SetRegion_JPN: return "JPja";
            case SetRegion_USA: return fr ? "USfr" : es ? "USes" : pt ? "USpt" : "USen";
            case SetRegion_EUR:
            case SetRegion_AUS:
                return fr ? "EUfr" : es ? "EUes" : pt ? "EUpt" : language == SetLanguage_DE ? "EUde"
                       : language == SetLanguage_IT ? "EUit" : language == SetLanguage_NL ? "EUnl"
                       : language == SetLanguage_RU ? "EUru" : "EUen";
            case SetRegion_HTK: return language == SetLanguage_KO ? "KRko" : "TWzh";
            case SetRegion_CHN: return "CNzh";
            }
            return "USen";
        }

        int Eula(bool title, char *out, unsigned cap)
        {
            Result rc = romfsMountFromDataArchive(kEulaData, NcmStorageId_BuiltInSystem, "eula");
            if (R_FAILED(rc)) {
                logging::LogLine("[legal] eula data rc=0x%X", rc);
                return -1;
            }
            SetRegion region = SetRegion_USA;
            char path[48];
            snprintf(path, sizeof(path), "eula:/%s/Eula.msbt.szs", EulaFolder(region));
            FILE *f = fopen(path, "rb");
            if (!f)
                f = fopen("eula:/USen/Eula.msbt.szs", "rb");
            u8 *packed = nullptr;
            long size = 0;
            if (f) {
                fseek(f, 0, SEEK_END);
                size = ftell(f);
                fseek(f, 0, SEEK_SET);
                if (size > 0 && (size_t)size <= kMaxArchiveText && (packed = (u8 *)malloc(size))
                    && fread(packed, 1, size, f) != (size_t)size) {
                    free(packed);
                    packed = nullptr;
                }
                fclose(f);
            }
            romfsUnmount("eula");

            size_t len = 0;
            u8 *msbt = packed ? Yaz0(packed, (size_t)size, len) : nullptr;
            free(packed);
            int n = -1;
            if (msbt) {
                /* Hong Kong and Taiwan have their own text where the archive fills it in. */
                if (region == SetRegion_HTK)
                    n = Message(msbt, len, title ? "Eula_Header_HKT" : "Eula_Content_HKT", out, cap);
                if (n < 8)
                    n = Message(msbt, len, title ? "Eula_Header" : "Eula_Content", out, cap);
                free(msbt);
            }
            if (n < 0)
                logging::LogLine("[legal] can't read %s", path);
            return n;
        }

        /// @brief The picture of the wireless marks, as set:sys holds it.
        int ELabel(char *out, unsigned cap)
        {
            if (R_FAILED(setsysInitialize()))
                return -1;
            u64 size = 0, got = 0;
            Result rc = setsysGetWirelessCertificationFileSize(&size);
            if (R_SUCCEEDED(rc) && size > 0 && size <= cap)
                rc = setsysGetWirelessCertificationFile(out, size, &got);
            setsysExit();
            if (R_FAILED(rc) || got == 0 || got > cap) {
                logging::LogLine("[legal] e-label rc=0x%X size=%llu", rc, (unsigned long long)size);
                return -1;
            }
            return (int)got;
        }

        int BatteryLot(char *out, unsigned cap)
        {
            if (R_FAILED(setcalInitialize()))
                return -1;
            SetBatteryLot lot = {};
            const Result rc = setcalGetBatteryLot(&lot);
            setcalExit();
            return R_FAILED(rc) ? -1 : snprintf(out, cap, "%.*s", (int)sizeof(lot.lot), lot.lot);
        }

        /// @brief The serial number of the first connected controller of a type.
        int PadSerial(HidsysUniquePadType type, char *out, unsigned cap)
        {
            if (R_FAILED(hidsysInitialize()))
                return -1;
            HidsysUniquePadId ids[10] = {};
            s32 count = 0;
            int n = -1;
            if (R_SUCCEEDED(hidsysGetUniquePadIds(ids, 10, &count))) {
                for (s32 i = 0; i < count && i < 10 && n < 0; i++) {
                    HidsysUniquePadType is = HidsysUniquePadType_Embedded;
                    if (R_FAILED(hidsysGetUniquePadType(ids[i], &is)) || is != type)
                        continue;
                    HidsysUniquePadSerialNumber serial = {};
                    if (R_FAILED(hidsysGetUniquePadSerialNumber(ids[i], &serial)))
                        serial.serial_number[0] = 0;
                    n = snprintf(out, cap, "%.*s", (int)sizeof(serial.serial_number), serial.serial_number);
                }
            }
            hidsysExit();
            return n;
        }

    } // namespace

    int Read(const char *key, char *out, unsigned cap)
    {
        if (!key || !out || cap < 8)
            return -1;
        out[0] = 0;
        if (strcmp(key, "eula") == 0)
            return Eula(false, out, cap);
        if (strcmp(key, "eulaTitle") == 0)
            return Eula(true, out, cap);
        if (strcmp(key, "elabel") == 0)
            return ELabel(out, cap);
        if (strcmp(key, "batteryLot") == 0)
            return BatteryLot(out, cap);
        if (strcmp(key, "serialL") == 0)
            return PadSerial(HidsysUniquePadType_LeftController, out, cap);
        if (strcmp(key, "serialR") == 0)
            return PadSerial(HidsysUniquePadType_RightController, out, cap);
        if (strcmp(key, "serialPad") == 0)
            return PadSerial(HidsysUniquePadType_FullKeyController, out, cap);
        return -1;
    }

} // namespace legal
