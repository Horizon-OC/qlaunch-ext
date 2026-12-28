/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "S2Network.hpp"
#include "S2Cursor.hpp"
#include "S2Dialog.hpp"
#include "S2Motion.hpp"
#include "MenuHost.hpp"
#include "LayoutApi.hpp"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace S2Network {

    bool ViewsPassword();

    using namespace S2Kit;
    using namespace S2Motion;

    namespace {

        constexpr int kRowSize = 32, kSubSize = 28, kPopupSize = 40;
        /* NetWifi's list items are 1280 wide and centred; the form keeps to the left of the Save button. */
        constexpr float kWidth = 1000.0f, kListWidth = 1280.0f, kListLeft = 320.0f, kTestLeft = 460.0f, kFormLeft = 80.0f, kFormWidth = 1120.0f; /* LCmnBtnSubRCnt* */
        constexpr float kNetworkRow = 112.0f, kFieldRow = 112.0f, kHeaderRow = 96.0f;
        constexpr float kInset = 36.0f, kTop = 24.0f, kBottom = 48.0f;
        /* The list: a header has an accent bar and its text low in it; a row's text starts 32 in, and its
           check mark or help button sits 64 past its right edge. */
        constexpr float kListHeader = 128.0f, kListHeaderText = 92.0f, kListInset = 32.0f, kMarkOut = 64.0f;
        /* A network's own page starts its rows lower; while searching, the text and spinner fill the screen. */
        constexpr float kNetworkTop = 64.0f, kSearchingCy = 561.0f;
        /* LNetFooterMarginSlideList: the support note with LCmnQrCode's code and address beside it. */
        constexpr float kSupportRow = 300.0f, kQrSide = 196.0f;
        constexpr float kSaveX = 1324.0f, kSaveY = 798.0f, kSaveW = 480.0f, kPaneX = 1280.0f;
        constexpr float kPopupRow = 94.0f, kPopupMinW = 480.0f, kPopupTop = 108.0f, kPopupBottom = 956.0f;
        constexpr unsigned kRefresh = 30, kSettle = 20;
        constexpr float kInfoRow = 50.0f; /* stock LSetTextInfoNet */
        /* A search gives up after this many tries, or this many refreshes (half a second each). */
        constexpr unsigned kSearchTries = 3, kSearchRefreshes = 90;
        constexpr int kMaxItems = 96, kMaxChoices = 4;

        enum View { ViewList, ViewNetwork, ViewDetail, ViewTest };
        enum Type { TypeHeader, TypeNetwork, TypeButton, TypeValue, TypeToggle, TypeInfo, TypeNote, TypeSpinner };

        struct Item {
            Type type;
            char id[40];      /* what the cursor follows; a network: "s<uuid>" or "f<ssid>" */
            char label[200];
            char value[100];
            float height;
            char bars;        /* '0'-'3', or 0 for no signal picture */
            bool locked, wired, connected, on, save;
            int security;
        };

        Item s_items[kMaxItems];
        int s_count = 0;

        const MenuHostApi *s_host = NULL;
        S2Document::Style s_style = {};
        S2Document::Area s_area = {};
        S2Cursor s_cursor;
        View s_view = ViewList;
        bool s_rootTest = false, s_open = false;
        char s_focus[40], s_listFocus[40], s_title[80];
        float s_scroll = 0.0f, s_listScroll = 0.0f, s_height = 0.0f, s_dx = 0.0f, s_opacity = 1.0f;
        Motion s_motion = {};
        unsigned s_age = 0, s_spin = 0;
        bool s_touching = false, s_dragged = false;
        int s_finger = 0;
        float s_downY = 0.0f, s_downScroll = 0.0f;
        float s_samples[kTouchSamples];
        int s_sampleCount = 0;

        /* The lists as the host gives them. */
        char s_saved[4096], s_found[2048], s_draftText[1024];
        bool s_scanning = false, s_dirty = false;
        /* A search that could not start yet, or found nothing, is asked for again. */
        bool s_scanWaiting = false;
        unsigned s_scanTries = 0, s_scanTime = 0;

        /* One view going and the next coming. */
        enum Trans { TransNone, TransOut, TransIn };
        Trans s_trans = TransNone;
        unsigned s_transFrame = 0;
        View s_next = ViewList;
        /* The network whose own page is open, and whether its settings were reached from there. */
        char s_netId[40], s_netName[200];
        bool s_netWired = false, s_fromNetwork = false;
        char s_nextWhat[48];
        S2Kit::InOut s_page = {};
        float s_shift = 0.0f;

        bool s_closing = false; /* the popup is on its way out */
        unsigned s_closeFrame = 0;
        char s_toggled[40];
        unsigned s_toggleFrame = 1000;

        /* What runs over the pages. */
        enum Flow { FlowNone, FlowNotice, FlowConnect, FlowConnected, FlowDelete, FlowDiscard, FlowSaved, FlowDns };
        /* What the connecting dialog is waiting for, and what its OK leads to. */
        enum Step { StepStart, StepJoin, StepTestStart, StepTest };
        enum After { AfterNothing, AfterList, AfterSignIn, AfterPassword };
        Step s_step = StepStart;
        After s_after = AfterNothing;
        char s_dropId[33] = {};          /* a cancelled new network, removed once its job has ended */
        constexpr unsigned kStage = 40;  /* each half shows at least one pass of the dots */
        Flow s_flow = FlowNone;
        unsigned s_flowFrame = 0;
        bool s_fresh = false, s_secured = false;
        char s_target[33];

        enum Test { TestWaiting, TestRunning, TestDone };
        Test s_test = TestWaiting;
        bool s_testOk = false;
        unsigned s_testFrame = 0;

        /* The popup: a network's commands, or a field's choices. */
        struct Choice { char text[48]; char command[12]; int value; };
        Choice s_choices[kMaxChoices];
        int s_choiceCount = 0, s_choice = 0, s_chosen = -1;
        bool s_popup = false;
        unsigned s_popupFrame = 0;
        char s_popupFor[40], s_beforeSave[40];
        float s_popupX = 0.0f, s_popupY = 0.0f, s_popupW = 480.0f;

        /* ---- the host ---- */

        int Get(const char *key)
        {
            int value = 0;
            return s_host->settingGet(key, &value) != 0 ? value : 0;
        }

        bool Set(const char *key, int value) { return s_host->settingSet(key, value) != 0; }

        bool SetText(const char *key, const char *value) { return s_host->settingSetText(key, value) != 0; }

        void Text(const char *key, char *out, unsigned cap)
        {
            out[0] = 0;
            if (s_host->settingText(key, out, cap) < 0) {
                out[0] = 0;
            }
        }

        void Say(const char *dialog, Flow flow)
        {
            s_flow = S2Dialog::Open(s_host, dialog) ? flow : FlowNone;
        }

        /// @brief A value of the draft, which is "field=value" lines.
        void Field(const char *name, char *out, size_t cap)
        {
            out[0] = 0;
            const size_t n = strlen(name);
            for (const char *line = s_draftText; line && *line;) {
                const char *end = strchr(line, '\n');
                if (strncmp(line, name, n) == 0 && line[n] == '=') {
                    const size_t length = end ? (size_t)(end - line) - n - 1 : strlen(line + n + 1);
                    snprintf(out, cap, "%.*s", (int)length, line + n + 1);
                    return;
                }
                line = end ? end + 1 : NULL;
            }
        }

        int Number(const char *name)
        {
            char text[16];
            Field(name, text, sizeof(text));
            return atoi(text);
        }

        void ReadDraft() { Text("inetDraft", s_draftText, sizeof(s_draftText)); }

        void Edit(const char *field, const char *value)
        {
            char edit[160];
            snprintf(edit, sizeof(edit), "%s=%s", field, value);
            if (SetText("inetDraft", edit)) {
                s_dirty = true;
            } else {
                Say("NetInputError", FlowNotice);
            }
            ReadDraft();
        }

        /* ---- the items ---- */

        /// @brief What the cursor knows an item by: rows come and go around it.
        int Key(const char *id)
        {
            unsigned h = 2166136261u;
            for (; *id; id++) {
                h = (h ^ (unsigned char)*id) * 16777619u;
            }
            return (int)(h & 0x7FFFFFFFu);
        }

        Item &Add(Type type, const char *id, const char *label, float height)
        {
            static Item spare;
            Item &item = s_count < kMaxItems ? s_items[s_count++] : spare;
            item = Item{};
            item.type = type;
            item.height = height;
            snprintf(item.id, sizeof(item.id), "%s", id);
            snprintf(item.label, sizeof(item.label), "%s", label);
            return item;
        }

        bool Takes(const Item &item)
        {
            return item.type == TypeNetwork || item.type == TypeButton || item.type == TypeValue || item.type == TypeToggle;
        }

        /// @brief Call f for each line of a text.
        template <typename F>
        void Lines(const char *text, F f)
        {
            char line[128];
            while (text && *text) {
                const char *end = strchr(text, '\n');
                snprintf(line, sizeof(line), "%.*s", (int)(end ? end - text : (int)strlen(text)), text);
                f(line);
                text = end ? end + 1 : NULL;
            }
        }

        void BuildList()
        {
            if (s_scanning) {
                Add(TypeSpinner, "", "Searching for networks...", s_area.h - kBottom);
                return;
            }
            bool wired = false;
            Add(TypeHeader, "", "Saved Networks", kListHeader);
            /* The wired network comes after the wireless ones, and is listed even with no cable. */
            for (int pass = 0; pass < 2; pass++) Lines(s_saved, [&](const char *line) {
                if (strlen(line) < 38 || line[36] != '\t' || (line[1] == '1') != (pass == 1)) {
                    return;
                }
                char id[40];
                snprintf(id, sizeof(id), "s%.32s", line + 4);
                Item &item = Add(TypeNetwork, id, line + 37, kNetworkRow);
                item.connected = line[0] == '1';
                item.wired = line[1] == '1';
                item.locked = line[2] == '1';
                item.bars = line[3] == '-' ? 0 : line[3];
                wired |= item.wired;
            });
            if (!wired) {
                Add(TypeNetwork, "w", "Wired Connection", kNetworkRow).wired = true;
            }
            Add(TypeHeader, "", "Networks Found", kListHeader);
            Lines(s_found, [&](const char *line) {
                if (strlen(line) < 3) {
                    return;
                }
                char id[40];
                snprintf(id, sizeof(id), "f%.38s", line + 2);
                Item &item = Add(TypeNetwork, id, line + 2, kNetworkRow);
                item.bars = line[0];
                item.security = line[1] - '0';
                item.locked = item.security != 0;
            });
            Add(TypeButton, "manual", "Manual Setup", kFieldRow);
            Add(TypeNote, "support", "If you can't find the network you're looking for, visit the Nintendo Support website:\nsupport.nintendo.com", kSupportRow);
            char mac[24], note[64];
            Text("mac", mac, sizeof(mac));
            snprintf(note, sizeof(note), "System MAC address: %s", mac);
            Add(TypeNote, "", note, 64.0f);
        }

        void FieldItem(const char *field, const char *label)
        {
            Item &item = Add(TypeValue, field, label, kFieldRow);
            Field(field, item.value, sizeof(item.value));
        }

        void ChoiceItem(const char *field, const char *label, const char *value)
        {
            Item &item = Add(TypeValue, field, label, kFieldRow);
            snprintf(item.value, sizeof(item.value), "%s", value);
        }

        void ToggleItem(const char *field, const char *label)
        {
            Add(TypeToggle, field, label, kFieldRow).on = Number(field) != 0;
        }

        const char *SecurityName(int security)
        {
            return security == 0 ? "None" : security == 1 ? "WEP" : security == 3 ? "WPA-Personal"
                   : security == 4 ? "WPA2-Personal" : "";
        }

        void BuildDetail()
        {
            if (!Number("wired")) {
                Add(TypeHeader, "", "Wireless Network", kHeaderRow);
                FieldItem("name", "Network Name");
                FieldItem("ssid", "SSID");
                const int security = Number("security");
                ChoiceItem("security", "Security", SecurityName(security));
                if (security != 0) {
                    FieldItem("password", "Enter Password");
                }
                ToggleItem("auto", "Auto-Connect");
                ToggleItem("hidden", "Connect to a Hidden Network");
            }
            Add(TypeHeader, "", "IP Address", kHeaderRow);
            const bool ip = Number("ipManual") != 0;
            ChoiceItem("ipManual", "IPv4 Address Settings", ip ? "Manual" : "Automatic");
            if (ip) {
                FieldItem("ip", "IP Address (IPv4)");
                FieldItem("mask", "Subnet Mask");
                FieldItem("gateway", "Gateway (IPv4)");
            }
            Add(TypeHeader, "", "DNS", kHeaderRow);
            const int mode = Number("dnsMode");
            const bool dns = mode == 3;
            static const char *const kDns[] = { "Automatic", "90DNS US", "90DNS EU", "Manual" };
            ChoiceItem("dnsMode", "DNS Settings", kDns[mode >= 0 && mode < 4 ? mode : 0]);
            if (dns) {
                FieldItem("dns1", "Primary DNS (IPv4)");
                FieldItem("dns2", "Secondary DNS (IPv4)");
            }
            Add(TypeHeader, "", "Proxy", kHeaderRow);
            ToggleItem("proxy", "Proxy Settings");
            if (Number("proxy")) {
                FieldItem("server", "Server");
                FieldItem("port", "Port");
                ToggleItem("proxyAuth", "Auto-Authentication");
                if (Number("proxyAuth")) {
                    FieldItem("user", "User");
                    FieldItem("userPassword", "Password");
                }
            }
            FieldItem("mtu", "MTU");
            Add(TypeButton, "save", "Save", kFieldRow).save = true;
        }

        void Info(const char *label, const char *value)
        {
            Item &item = Add(TypeInfo, "", label, kInfoRow);
            snprintf(item.value, sizeof(item.value), "%s", value);
        }

        void BuildTest()
        {
            if (s_test != TestDone) {
                Add(TypeSpinner, "", "Testing connection...", 420.0f);
                return;
            }
            Add(TypeNote, "", "Connection test complete.", 128.0f);
            char text[72];
            Text("inetName", text, sizeof(text));
            if (text[0]) {
                Info("Connection Name", text);
            }
            Text("inetSsid", text, sizeof(text));
            if (text[0]) {
                Info("SSID", text);
            }
            Info("Internet Connection", s_testOk ? "Success" : "Failed");
            Text("inetIp", text, sizeof(text));
            if (text[0]) {
                Info("IP Address (IPv4)", text);
            }
        }

        void BuildNetwork()
        {
            Add(TypeButton, "connect", s_netWired ? "Connect to Wired Network" : "Connect to This Network", kFieldRow);
            Add(TypeButton, "detail", "Change Settings", kFieldRow);
            if (s_netWired) {
                Add(TypeButton, "reset", "Restore Defaults", kFieldRow);
            } else {
                Add(TypeButton, "delete", "Clear Settings", kFieldRow);
            }
        }

        void Build()
        {
            s_count = 0;
            if (s_view == ViewList) {
                BuildList();
            } else if (s_view == ViewNetwork) {
                BuildNetwork();
            } else if (s_view == ViewDetail) {
                BuildDetail();
            } else {
                BuildTest();
            }
            s_height = (s_view == ViewList ? 0.0f : s_view == ViewNetwork ? kNetworkTop : kTop) + kBottom;
            for (int i = 0; i < s_count; i++) {
                s_height += s_items[i].save ? 0.0f : s_items[i].height;
            }
        }

        /* ---- where things are ---- */

        bool ListWide() { return s_view == ViewList || s_view == ViewNetwork; }
        float Left() { return (s_view == ViewDetail ? kFormLeft : ListWide() ? kListLeft : kTestLeft) + s_dx; }
        float Width() { return ListWide() ? kListWidth : s_view == ViewDetail ? kFormWidth : kWidth; }

        float Top() { return s_view == ViewList ? 0.0f : s_view == ViewNetwork ? kNetworkTop : kTop; }

        /// @return The item's top within the page, before scrolling.
        float Offset(int index)
        {
            float y = Top();
            for (int i = 0; i < index; i++) {
                y += s_items[i].save ? 0.0f : s_items[i].height;
            }
            return y;
        }

        float ItemY(int index) { return s_items[index].save ? kSaveY : s_area.y + Offset(index) - s_scroll; }

        Box ItemBox(int index)
        {
            const Item &item = s_items[index];
            return item.save ? Snap(kSaveX + s_dx, kSaveY, kSaveW, item.height)
                             : Snap(Left(), ItemY(index), Width(), item.height);
        }

        float MaxScroll() { return s_height > s_area.h ? s_height - s_area.h : 0.0f; }
        float Within(float scroll) { return scroll < 0.0f ? 0.0f : scroll > MaxScroll() ? MaxScroll() : scroll; }

        int Focused()
        {
            for (int i = 0; i < s_count; i++) {
                if (Takes(s_items[i]) && strcmp(s_items[i].id, s_focus) == 0) {
                    return i;
                }
            }
            return -1;
        }

        int First()
        {
            for (int i = 0; i < s_count; i++) {
                if (Takes(s_items[i])) {
                    return i;
                }
            }
            return -1;
        }

        void Focus(int index)
        {
            snprintf(s_focus, sizeof(s_focus), "%s", index >= 0 ? s_items[index].id : "");
        }

        /// @brief Keep the cursor on something after the items have changed.
        void Settle()
        {
            if (Focused() < 0) {
                Focus(First());
            }
            s_scroll = Within(s_scroll);
        }

        void Show(int index, const Follow &how)
        {
            if (index < 0 || s_items[index].save) {
                return;
            }
            const float at = s_motion.frame < s_motion.frames ? s_motion.to : s_scroll;
            /* With nothing more to move to, what follows comes into view too. */
            bool last = true;
            for (int i = index + 1; i < s_count; i++) {
                last = last && (!Takes(s_items[i]) || s_items[i].save);
            }
            const float to = index == First() ? 0.0f
                             : last           ? MaxScroll()
                             : Within(Lock(at, Offset(index), s_items[index].height, s_area.h, s_style.scrollMargin));
            if (to != at) {
                S2Motion::Start(s_motion, s_scroll, to, how.frames, how.ease);
            }
        }

        void Move(int by, bool repeat)
        {
            const int from = Focused();
            int to = from + by;
            while (to >= 0 && to < s_count && (!Takes(s_items[to]) || s_items[to].save)) {
                to += by;
            }
            if (from >= 0 && !s_items[from].save && to >= 0 && to < s_count) {
                s_cursor.Left(Key(s_items[from].id));
                Focus(to);
                Show(to, repeat ? kRepeat : kPress);
                Play(repeat ? s_style.repeatClip : s_style.cursorClip);
            } else if (!repeat) {
                s_cursor.Limit(0, by);
                if (by < 0) {
                    S2Motion::Start(s_motion, s_scroll, 0.0f, kPress.frames, kPress.ease);
                } else {
                    S2Motion::Start(s_motion, s_scroll, MaxScroll(), kPress.frames, kPress.ease);
                }
                Play("Cmn_Btn_Cursor_Limit");
            }
        }

        /* ---- the views ---- */

        void ResetView(View view)
        {
            s_view = view;
            s_scroll = 0.0f;
            s_motion = {};
            s_focus[0] = 0;
            s_popup = s_closing = false;
            s_toggled[0] = 0;
            s_touching = false;
            s_cursor.Reset();
        }

        void ReadLists()
        {
            Text("inetSaved", s_saved, sizeof(s_saved));
            Text("inetFound", s_found, sizeof(s_found));
        }

        void Search()
        {
            s_scanning = true;
            s_scanWaiting = !Set("inetScan", 1); /* busy, usually connecting */
            s_scanTries = 1;
            s_scanTime = 0;
            s_age = 0;
        }

        /// @brief Every refresh of a search: wait, ask again, or be done with it.
        void ContinueSearch()
        {
            if (++s_scanTime >= kSearchRefreshes) {
                s_scanning = false;
                return;
            }
            if (s_scanWaiting) {
                s_scanWaiting = !Set("inetScan", 1);
                return;
            }
            if (Get("inetScan") == 1) {
                return;
            }
            char found[2048];
            Text("inetFound", found, sizeof(found));
            if (!found[0] && s_scanTries < kSearchTries && Get("inetRadio")) {
                s_scanTries++;
                s_scanWaiting = !Set("inetScan", 1);
                return;
            }
            s_scanning = false;
        }

        void ToList()
        {
            ResetView(ViewList);
            s_fromNetwork = false;
            snprintf(s_title, sizeof(s_title), "Internet Settings");
            ReadLists();
            Build();
            snprintf(s_focus, sizeof(s_focus), "%s", s_listFocus);
            s_scroll = Within(s_listScroll);
            Settle();
        }

        void ToNetwork(const char *focus)
        {
            ResetView(ViewNetwork);
            s_fromNetwork = false;
            snprintf(s_title, sizeof(s_title), "%.79s", s_netName);
            Build();
            snprintf(s_focus, sizeof(s_focus), "%s", focus);
            Settle();
        }

        void ToDetail(const char *what)
        {
            if (!SetText("inetOpen", what)) {
                Say("NetConnectFailure", FlowNotice);
                return;
            }
            s_fromNetwork = s_view == ViewNetwork;
            if (s_view == ViewList) {
                snprintf(s_listFocus, sizeof(s_listFocus), "%s", s_focus);
                s_listScroll = s_scroll;
            }
            ReadDraft();
            ResetView(ViewDetail);
            s_dirty = false;
            if (Number("wired")) {
                snprintf(s_title, sizeof(s_title), "Wired Connection");
            } else if (Number("fresh")) {
                snprintf(s_title, sizeof(s_title), "Manual Setup");
            } else {
                Field("name", s_title, sizeof(s_title));
            }
            Build();
            Settle();
        }

        void Go(View view, const char *what);
        void BeginConnect();

        /// @brief Connect to the saved profile of s_target, once nothing else is running.
        void Connect(bool fresh, bool secured)
        {
            s_fresh = fresh;
            s_secured = secured;
            s_step = StepStart;
            s_after = AfterNothing;
            s_flowFrame = 0;
            /* A network still on automatic DNS is offered 90DNS first. */
            char what[48];
            snprintf(what, sizeof(what), "saved:%s", s_target);
            if (SetText("inetOpen", what)) {
                ReadDraft();
                if (Number("dnsMode") == 0) {
                    Say("NetUse90Dns", FlowDns);
                    return;
                }
            }
            BeginConnect();
        }

        void BeginConnect()
        {
            S2Dialog::ResetNetwork(s_view == ViewNetwork && s_netWired);
            Say("NetConnecting", FlowConnect);
        }

        /// @brief The password of the field under the cursor, in a popup.
        void ShowPassword()
        {
            char password[0x41] = {};
            Text(strcmp(s_focus, "userPassword") == 0 ? "inetProxyPassword" : "inetPassword", password, sizeof(password));
            /* A long one has no spaces to wrap at. */
            char shown[0x60] = {};
            for (size_t i = 0, n = 0; password[i] && n + 2 < sizeof(shown); i++) {
                if (i && i % 32 == 0) {
                    shown[n++] = '\n';
                }
                shown[n++] = password[i];
            }
            S2Dialog::SetMessage(shown[0] ? shown : "No password is saved.");
            Say("NetPassword", FlowNotice);
        }

        /// @brief A network that was found and is not saved yet.
        void Join(const Item &item)
        {
            if (item.security != 0 && item.security != 3 && item.security != 4) {
                Say("NetUnsupported", FlowNotice);
                return;
            }
            char what[48];
            snprintf(what, sizeof(what), "found:%d%.32s", item.security, item.label);
            if (!SetText("inetOpen", what)) {
                return;
            }
            if (item.security != 0 && !SetText("inetType", "password")) {
                return;
            }
            if (!Set("inetSave", 1)) {
                Say("NetInputError", FlowNotice);
                return;
            }
            Text("inetSavedId", s_target, sizeof(s_target));
            ReadLists();
            Connect(true, item.security != 0);
        }

        /* ---- the popup ---- */

        void AddChoice(const char *text, const char *command, int value)
        {
            if (s_choiceCount < kMaxChoices) {
                Choice &c = s_choices[s_choiceCount++];
                snprintf(c.text, sizeof(c.text), "%s", text);
                snprintf(c.command, sizeof(c.command), "%s", command);
                c.value = value;
            }
        }

        /// @brief Where stock puts it: a network's commands below the row or above it, a value's choices
        /// over the row with the one in use on it.
        void OpenPopup(int index, bool menu)
        {
            const Box b = ItemBox(index);
            const float y = ItemY(index), h = s_items[index].height, all = (float)s_choiceCount * kPopupRow;
            s_popup = true;
            s_popupFrame = 0;
            snprintf(s_popupFor, sizeof(s_popupFor), "%s", s_items[index].id);
            /* As wide as its longest entry, with room for the radio mark of a choice. */
            s_popupW = kPopupMinW;
            for (int i = 0; i < s_choiceCount; i++) {
                const float wide = UiWidth(kPopupSize, s_choices[i].text) + 2.0f * kInset + (menu ? 0.0f : 80.0f);
                s_popupW = wide > s_popupW ? wide : s_popupW;
            }
            s_popupX = (float)(b.x + b.w) * kPx + 6.0f - s_popupW;
            if (menu) {
                s_popupY = y + h * 0.5f <= 532.0f ? y + h + 14.0f : y - 14.0f - all;
                s_popupX = y + h * 0.5f <= 532.0f ? s_popupX : s_popupX - 12.0f;
            } else {
                s_popupY = y + (h - kPopupRow) * 0.5f - (float)s_choice * kPopupRow;
                while (s_popupY < kPopupTop) {
                    s_popupY += kPopupRow;
                }
                while (s_popupY + all > kPopupBottom) {
                    s_popupY -= kPopupRow;
                }
            }
            Play(s_style.decideClip);
        }

        /// @brief A saved network has a page of its own.
        void OpenNetwork(const Item &item)
        {
            snprintf(s_netId, sizeof(s_netId), "%s", item.id);
            snprintf(s_netName, sizeof(s_netName), "%s", item.label);
            s_netWired = item.wired;
            snprintf(s_listFocus, sizeof(s_listFocus), "%s", s_focus);
            s_listScroll = s_scroll;
            Go(ViewNetwork, "");
        }

        /// @brief One of the three commands of a network's page. "w" is the wired row with no profile yet.
        void Command(const char *command)
        {
            const bool saved = s_netId[0] == 's';
            const char *uuid = s_netId + 1;
            if (strcmp(command, "connect") == 0) {
                if (saved) {
                    snprintf(s_target, sizeof(s_target), "%.32s", uuid);
                    Connect(false, false);
                } else if (SetText("inetOpen", "wired") && Set("inetSave", 1)) {
                    Text("inetSavedId", s_target, sizeof(s_target));
                    Connect(true, false);
                }
            } else if (strcmp(command, "detail") == 0) {
                char what[48];
                snprintf(what, sizeof(what), "saved:%.32s", uuid);
                Go(ViewDetail, saved ? what : "wired");
            } else {
                /* Both take the saved profile away; the wired row stays, at its defaults. */
                snprintf(s_target, sizeof(s_target), "%.32s", uuid);
                Say(strcmp(command, "reset") == 0 ? "NetReset" : "NetDelete", FlowDelete);
            }
        }

        void FieldChoices(int index)
        {
            const char *field = s_items[index].id;
            s_choiceCount = 0;
            const int now = Number(field);
            if (strcmp(field, "security") == 0) {
                AddChoice("None", "", 0);
                AddChoice("WPA-Personal", "", 3);
                AddChoice("WPA2-Personal", "", 4);
            } else if (strcmp(field, "dnsMode") == 0) {
                AddChoice("Automatic", "", 0);
                AddChoice("90DNS US", "", 1);
                AddChoice("90DNS EU", "", 2);
                AddChoice("Manual", "", 3);
            } else {
                AddChoice("Automatic", "", 0);
                AddChoice("Manual", "", 1);
            }
            s_chosen = -1;
            for (int i = 0; i < s_choiceCount; i++) {
                s_chosen = s_choices[i].value == now ? i : s_chosen;
            }
            s_choice = s_chosen < 0 ? 0 : s_chosen;
            OpenPopup(index, false);
        }

        void ClosePopup()
        {
            s_popup = false;
            s_closing = true;
            s_closeFrame = 0;
        }

        /// @brief Give way to another view; the switch happens when this one has gone.
        void Go(View view, const char *what)
        {
            s_next = view;
            snprintf(s_nextWhat, sizeof(s_nextWhat), "%s", what);
            s_trans = TransOut;
            s_transFrame = 0;
            s_touching = false;
            s_cursor.touched = -1;
        }

        void Choose()
        {
            const Choice c = s_choices[s_choice];
            ClosePopup();
            Play(s_style.decideClip);
            char value[8];
            snprintf(value, sizeof(value), "%d", c.value);
            Edit(s_popupFor, value);
            Build();
            Settle();
        }

        /* ---- using an item ---- */

        void Save()
        {
            if (!Set("inetSave", 1)) {
                Say("NetInputError", FlowNotice);
                return;
            }
            s_dirty = false;
            Say("NetSaved", FlowSaved);
        }

        /// @brief The keyboard for a field. The host opens it; false when nothing changed.
        void Enter(const char *field)
        {
            if (SetText("inetType", field)) {
                s_dirty = true;
            }
            ReadDraft();
        }

        void Use(int index)
        {
            if (index < 0) {
                return;
            }
            const Item item = s_items[index];
            s_cursor.Light(Key(item.id));
            if (item.type == TypeNetwork) {
                if (item.id[0] == 'f') {
                    Play(s_style.decideClip);
                    Join(item);
                } else {
                    Play(s_style.decideClip);
                    OpenNetwork(item);
                }
            } else if (item.type == TypeToggle) {
                Edit(item.id, item.on ? "0" : "1");
                snprintf(s_toggled, sizeof(s_toggled), "%s", item.id);
                s_toggleFrame = 0;
                Play(s_style.toggleClip);
            } else if (s_view == ViewNetwork) {
                Play(s_style.decideClip);
                Command(item.id);
            } else if (strcmp(item.id, "manual") == 0) {
                Play(s_style.decideClip);
                Go(ViewDetail, "manual");
            } else if (strcmp(item.id, "save") == 0) {
                Play(s_style.decideClip);
                Save();
            } else if (strcmp(item.id, "security") == 0 || strcmp(item.id, "ipManual") == 0
                       || strcmp(item.id, "dnsMode") == 0) {
                FieldChoices(index);
                return;
            } else {
                Play(s_style.decideClip);
                Enter(item.id);
            }
            Build();
            Settle();
        }

        /* ---- what runs by itself ---- */

        /// @brief Show the result; OK then does `after`.
        void Finish(S2Dialog::NetStage stage, After after)
        {
            S2Dialog::SetNetwork(stage);
            s_flow = FlowConnected;
            s_after = after;
            ReadLists();
            Build();
            Settle();
        }

        /// @brief Join the network, then reach the internet through it.
        void TickConnect()
        {
            s_flowFrame++;
            const bool idle = Get("inetJob") != 1;
            switch (s_step) {
            case StepStart:
                if (idle) {
                    s_step = StepJoin;
                    s_flowFrame = 0;
                    if (!SetText("inetConnect", s_target)) {
                        Finish(S2Dialog::NetJoinFailed, AfterNothing);
                    }
                }
                break;
            case StepJoin:
                if (s_flowFrame < kStage || !idle) {
                    break;
                }
                if (Get("inetJob") == 2) {
                    S2Dialog::SetNetwork(S2Dialog::NetTesting);
                    s_step = StepTestStart;
                } else if (Get("inetSignIn")) {
                    Finish(S2Dialog::NetNeedsSignIn, AfterSignIn); /* it did connect: keep it */
                } else {
                    /* A network that never connected is not kept. */
                    if (s_fresh) {
                        SetText("inetRemove", s_target);
                    }
                    Finish(S2Dialog::NetJoinFailed, s_fresh && s_secured ? AfterPassword : AfterNothing);
                }
                break;
            case StepTestStart:
                s_step = StepTest;
                s_flowFrame = 0;
                if (!Set("inetTest", 1)) {
                    Finish(S2Dialog::NetTestFailed, AfterList);
                }
                break;
            case StepTest:
                if (s_flowFrame >= kStage && idle) {
                    Finish(Get("inetJob") == 2 ? S2Dialog::NetSuccess : S2Dialog::NetTestFailed, AfterList);
                }
                break;
            }
        }

        void Tick()
        {
            if (s_flow == FlowConnect) {
                TickConnect();
            }
            if (s_dropId[0] && Get("inetJob") != 1) {
                SetText("inetRemove", s_dropId);
                s_dropId[0] = 0;
                ReadLists();
                Build();
                Settle();
            }
            if (s_view == ViewTest) {
                s_testFrame++;
                if (s_test == TestWaiting && Get("inetJob") != 1) {
                    s_test = Set("inetTest", 1) ? TestRunning : TestDone;
                    s_testOk = false;
                    s_testFrame = 0;
                } else if (s_test == TestRunning && s_testFrame >= kSettle && Get("inetJob") != 1) {
                    s_testOk = Get("inetJob") == 2;
                    s_test = TestDone;
                    Build();
                }
            } else if (s_view == ViewList && ++s_age >= kRefresh) {
                s_age = 0;
                if (s_scanning) {
                    ContinueSearch();
                }
                ReadLists();
                Build();
                Settle();
            }
        }

        /* ---- drawing ---- */

        void Spinner(const char *prefix, float cx, float cy, Rgb c)
        {
            const int half = 40, step = (int)(s_spin % (unsigned)(2 * half));
            char name[20];
            snprintf(name, sizeof(name), "%s_%02d", prefix, step % half);
            const Sprite *sp = Find(name);
            if (sp) {
                const bool turned = step >= half; /* the ring is symmetric */
                Blit(Round(cx / kPx) - sp->w / 2, Round(cy / kPx) - sp->h / 2, sp->w, sp->h,
                     turned ? sp->x + sp->w : sp->x, turned ? sp->y + sp->h : sp->y,
                     turned ? -sp->w : sp->w, turned ? -sp->h : sp->h, c, 1.0f);
            }
        }

        void Icon(const char *name, float cx, float cy, Rgb c)
        {
            const Sprite *sp = Find(name);
            if (sp) {
                Blit(Round(cx / kPx - sp->w * 0.5f), Round(cy / kPx - sp->h * 0.5f), sp->w, sp->h,
                     sp->x, sp->y, sp->w, sp->h, c, 1.0f);
            }
        }

        /// @brief LCmnBtnPartsToggle, without the slide.
        void Toggle(float right, float cy, float t, const S2Document::Ink &ink)
        {
            const Sprite *base = Find("toggle_base");
            if (!base) {
                return;
            }
            const float w = (float)base->w * kPx, h = (float)base->h * kPx, x = right - w;
            const Rgb off = ink.toggleOff, on = ink.accent;
            const Rgb body = { off.r + (on.r - off.r) * t, off.g + (on.g - off.g) * t, off.b + (on.b - off.b) * t };
            Blit(Round(x / kPx), Round((cy - h * 0.5f) / kPx), base->w, base->h, base->x, base->y, base->w, base->h,
                 body, 1.0f);
            Icon("toggle_knob", x + h * 0.5f + (w - h) * t, cy, { 1.0f, 1.0f, 1.0f });
        }

        void DrawItem(int i, const S2Document::Ink &ink)
        {
            const Item &item = s_items[i];
            const float left = Left(), width = Width(), y = ItemY(i), cy = y + item.height * 0.5f, right = left + width - kInset;
            switch (item.type) {
            case TypeHeader:
                if (s_view == ViewList) {
                    const float at = y + kListHeaderText;
                    Fill(Round((left + 8.0f) / kPx), Round((at - 16.0f) / kPx), 4, 21, ink.text);
                    UiLine(kSubSize, item.label, left + kListInset, at, ink.sub);
                    HLine(left + 4.0f, y + item.height - 1.0f, width - 8.0f, ink.rule);
                } else {
                    UiLine(kSubSize, item.label, left + kInset, cy, ink.sub);
                }
                break;
            case TypeNetwork: {
                const float mark = left + width + kMarkOut;
                if (item.connected) {
                    Icon("radio_on", mark, cy, ink.accent);
                    Icon("check_mark", mark, cy, { 1.0f, 1.0f, 1.0f });
                } else if (item.wired) {
                    Icon("radio", mark, cy, ink.sub);
                    UiLine(kRowSize, "?", mark - UiWidth(kRowSize, "?") * 0.5f, cy, ink.sub);
                }
                UiLine(kRowSize, item.label, left + kListInset, cy, ink.text);
                if (item.bars) {
                    char name[16];
                    snprintf(name, sizeof(name), "net_wifi%c_i", item.bars);
                    Icon(name, left + width - 118.0f, cy, ink.rule);
                    name[10] = 'a';
                    Icon(name, left + width - 118.0f, cy, ink.text);
                }
                if (item.locked) {
                    Icon("net_lock", left + width - 58.0f, cy, ink.text);
                }
                HLine(left + 4.0f, y + item.height - 1.0f, width - 8.0f, ink.rule);
                break;
            }
            case TypeButton: {
                const Box b = ItemBox(i);
                if (item.save) {
                    Nine("card", b.x, b.y, b.w, b.h, ink.plate);
                    UiLine(kRowSize, item.label, (float)b.x * kPx + ((float)b.w * kPx - UiWidth(kRowSize, item.label)) * 0.5f, cy, ink.text);
                } else {
                    UiLine(kRowSize, item.label, left + (ListWide() ? kListInset : kInset), cy, ink.text);
                    HLine(left + 4.0f, y + item.height - 1.0f, width - 8.0f, ink.rule);
                }
                break;
            }
            case TypeValue:
            case TypeToggle:
                UiLine(kRowSize, item.label, left + kInset, cy, ink.text);
                if (item.type == TypeToggle) {
                    float t = item.on ? 1.0f : 0.0f;
                    if (strcmp(item.id, s_toggled) == 0) {
                        t = Clamp01(Eval(item.on ? s_style.toggle->in : s_style.toggle->out, (float)s_toggleFrame,
                                         item.on ? 1.0f : 0.0f));
                    }
                    Toggle(right, cy, t, ink);
                } else {
                    UiLine(kSubSize, item.value, right - UiWidth(kSubSize, item.value), cy, ink.accent);
                }
                HLine(left + 4.0f, y + item.height - 1.0f, width - 8.0f, ink.rule);
                break;
            case TypeInfo:
                UiLine(kSubSize, item.label, left + kInset, cy, ink.text);
                UiLine(kSubSize, item.value, right - UiWidth(kSubSize, item.value), cy, ink.sub);
                HLine(left + 4.0f, y + item.height - 1.0f, width - 8.0f, ink.rule);
                break;
            case TypeNote:
                if (strcmp(item.id, "support") == 0) {
                    const float qrLeft = left + width - kListInset - kQrSide, qrTop = y + 40.0f;
                    Paragraph(kSubSize, item.label, left + kListInset, qrTop, qrLeft - left - 3.0f * kListInset, ink.sub,
                              true, false);
                    const Box back = Snap(qrLeft, qrTop, kQrSide, kQrSide);
                    Fill(back.x, back.y, back.w, back.h, { 1.0f, 1.0f, 1.0f });
                    Icon("qr", qrLeft + kQrSide * 0.5f, qrTop + kQrSide * 0.5f, { 0.18f, 0.18f, 0.18f });
                    const char *url = "support.nintendo.com";
                    UiLine(kSubSize, url, qrLeft + (kQrSide - UiWidth(kSubSize, url)) * 0.5f, qrTop + kQrSide + 28.0f,
                           ink.sub);
                    break;
                }
                Paragraph(kSubSize, item.label, left, y + 24.0f, width, ink.sub, true, true);
                break;
            case TypeSpinner:
                Paragraph(kSubSize, item.label, left, kSearchingCy - 88.0f, width, ink.text, true, true);
                Spinner("load", left + width * 0.5f, kSearchingCy + 24.0f, ink.sub);
                break;
            }
        }

    } // namespace

    void SetStyle(const S2Document::Style &style) { s_style = style; }

    void Open(const MenuHostApi *host, S2Document::Area area, bool test, const S2Kit::InOut &page, float shift)
    {
        s_host = host;
        s_area = area;
        s_open = true;
        s_rootTest = test;
        s_flow = FlowNone;
        s_trans = TransNone;
        s_page = page;
        s_shift = shift;
        s_age = s_spin = 0;
        s_saved[0] = s_found[0] = s_draftText[0] = 0;
        s_listFocus[0] = 0;
        s_listScroll = 0.0f;
        s_scanning = false;
        if (test) {
            ResetView(ViewTest);
            snprintf(s_title, sizeof(s_title), "Connection Test");
            s_test = TestWaiting;
            Build();
            return;
        }
        ToList();
        if (Get("inetRadio")) {
            Search();
        } else {
            Say("NetFlightMode", FlowNotice);
        }
        Build();
        Settle();
    }

    void Close()
    {
        s_open = false;
        s_popup = s_closing = false;
        s_flow = FlowNone;
    }

    const char *Title() { return s_title; }

    void Draw(const MenuHostApi *host, const S2Document::Ink &ink, float opacity, float dx)
    {
        s_host = host;
        s_dx = dx;
        s_opacity = opacity;
        s_spin++;
        s_popupFrame++;
        s_toggleFrame++;
        s_closeFrame++;
        s_cursor.Tick();
        S2Motion::Step(s_motion, s_scroll);
        Tick();

        float shown = 1.0f;
        if (s_trans == TransOut) {
            shown = Clamp01(Eval(s_page.out, (float)++s_transFrame, 0.0f));
            if ((float)s_transFrame >= LastFrame(s_page.out)) {
                if (s_next == ViewDetail) {
                    ToDetail(s_nextWhat);
                } else if (s_next == ViewNetwork) {
                    ToNetwork(s_nextWhat);
                } else {
                    ToList();
                }
                s_trans = TransIn;
                s_transFrame = 0;
                shown = 0.0f;
            }
        } else if (s_trans == TransIn) {
            shown = Clamp01(Eval(s_page.in, (float)++s_transFrame, 1.0f));
            s_trans = (float)s_transFrame >= LastFrame(s_page.in) ? TransNone : TransIn;
        }
        s_dx = dx + s_shift * (1.0f - shown);
        s_opacity = opacity * shown;
        SetOpacity(s_opacity);
        const int held = Focused();
        const int focus = held >= 0 ? Key(s_items[held].id) : -1;
        for (int pass = 0; pass < 2; pass++) { /* the cursor over its neighbours' lines */
            for (int i = 0; i < s_count; i++) {
                const float y = ItemY(i);
                /* What passes the area's ends is left to the header and footer. */
                if (!s_items[i].save && (y + s_items[i].height <= s_area.y || y >= s_area.y + s_area.h)) {
                    continue;
                }
                if (!pass) {
                    if (Takes(s_items[i])) {
                        s_cursor.Base(s_style, ItemBox(i), Key(s_items[i].id), focus, ink.focus, s_opacity);
                    }
                    DrawItem(i, ink);
                } else if (Takes(s_items[i])) {
                    s_cursor.Over(s_style, ItemBox(i), Key(s_items[i].id), s_popup ? -1 : focus, ink.text, s_opacity,
                                  s_touching);
                }
            }
        }
        if (s_view == ViewDetail) {
            const Box line = Snap(kPaneX + s_dx, s_area.y + 32.0f, 2.0f, s_area.h - 64.0f);
            Fill(line.x, line.y, line.w, line.h, ink.rule);
        }
        if (MaxScroll() > 0.0f) {
            const float track = s_area.h - 20.0f, bar = track * s_area.h / s_height;
            const float x = s_view == ViewDetail ? kPaneX - 16.0f : 1878.0f;
            const Box b = Snap(x, s_area.y + 10.0f + (track - bar) * Clamp01(s_scroll / MaxScroll()), 6.0f, bar);
            Fill(b.x, b.y, b.w, b.h, ink.rule);
        }
    }

    void DrawOver(const S2Document::Ink &ink)
    {
        if (!s_open || !(s_popup || (s_closing && (float)s_closeFrame < LastFrame(s_style.popup->out)))) {
            return;
        }
        const float shown = Clamp01(s_popup ? Eval(s_style.popup->in, (float)s_popupFrame, 1.0f)
                                            : Eval(s_style.popup->out, (float)s_closeFrame, 0.0f));
        SetOpacity(shown);
        Fill(0, 0, 1280, 720, { 0.0f, 0.0f, 0.0f }, 0.5f);
        const Box plate = Snap(s_popupX, s_popupY, s_popupW, (float)s_choiceCount * kPopupRow);
        Nine("card", plate.x, plate.y, plate.w, plate.h, ink.plate);
        for (int i = 0; i < s_choiceCount; i++) {
            const Box item = Snap(s_popupX, s_popupY + (float)i * kPopupRow, s_popupW, kPopupRow);
            const float cy = s_popupY + ((float)i + 0.5f) * kPopupRow;
            if (i == s_choice) {
                Nine("btn_base", item.x, item.y, item.w, item.h, ink.focus);
            }
            UiLine(kPopupSize, s_choices[i].text, s_popupX + kInset, cy, i == s_chosen ? ink.accent : ink.text);
            if (i == s_chosen) {
                Icon("radio_on", s_popupX + s_popupW - 56.0f, cy, ink.accent);
                Icon("radio_dot", s_popupX + s_popupW - 56.0f, cy, { 1.0f, 1.0f, 1.0f });
            } else if (s_chosen >= 0) {
                Icon("radio", s_popupX + s_popupW - 56.0f, cy, ink.rule);
            }
        }
        const Box f = Snap(s_popupX, s_popupY + (float)s_choice * kPopupRow, s_popupW, kPopupRow);
        Shadow("btn_line_sh", 11, f.x - 4, f.y - 4, f.w + 8, f.h + 8);
        CursorLine("btn_line", f.x - 4, f.y - 4, f.w + 8, f.h + 8, 11);
        SetOpacity(1.0f);
    }

    void Input(const MenuHostApi *host, const S2Document::Pad &pad)
    {
        s_host = host;
        const unsigned long long moves = pad.moves;
        if (s_trans != TransNone) {
            return;
        }
        if (s_popup) {
            const int at = (int)floorf((pad.y - s_popupY) / kPopupRow);
            if (pad.tapped) {
                if (pad.x >= s_popupX && pad.x < s_popupX + s_popupW && at >= 0 && at < s_choiceCount) {
                    s_choice = at;
                    Choose();
                } else {
                    Play(s_style.cancelClip);
                    ClosePopup();
                }
            } else if (pad.down & HidNpadButton_A) {
                Choose();
            } else if (moves & (HidNpadButton_AnyUp | HidNpadButton_AnyDown)) {
                const int to = s_choice + ((moves & HidNpadButton_AnyUp) ? -1 : 1);
                if (to >= 0 && to < s_choiceCount) {
                    s_choice = to;
                    Play(s_style.cursorClip);
                }
            }
            return;
        }

        const LayoutTouch *t = NULL;
        for (int i = 0; pad.touches && i < pad.touchCount; i++) {
            const LayoutTouch &touch = pad.touches[i];
            if (touch.phase == kLayoutTouchDown && !s_touching) {
                s_touching = true;
                s_dragged = false;
                s_finger = touch.fingerId;
                s_downY = touch.y;
                s_downScroll = s_scroll;
                s_sampleCount = 0;
                s_motion.frames = 0;
                s_cursor.touched = -1;
                s_cursor.touchFrame = 0;
                for (int k = 0; k < s_count; k++) {
                    const Box b = ItemBox(k);
                    const float x0 = (float)b.x * kPx, y0 = (float)b.y * kPx;
                    if (Takes(s_items[k]) && touch.x >= x0 && touch.x < x0 + (float)b.w * kPx && touch.y >= y0
                        && touch.y < y0 + (float)b.h * kPx) {
                        s_cursor.touched = Key(s_items[k].id);
                    }
                }
            }
            if (s_touching && touch.fingerId == s_finger) {
                t = &touch;
            }
        }
        if (s_touching) {
            if (t && (s_dragged || fabsf(t->y - s_downY) > kDragStart)) {
                s_scroll = Within(s_downScroll + s_downY - t->y);
                s_dragged = true;
                s_cursor.touched = -1;
            }
            if (t) {
                s_samples[s_sampleCount++ % kTouchSamples] = t->y;
            }
            if (!t || t->phase == kLayoutTouchUp) {
                if (s_dragged && s_sampleCount >= 2 && s_scroll > 0.0f && s_scroll < MaxScroll()) {
                    int frames = 0;
                    const float v = Fling(s_samples, s_sampleCount, frames);
                    S2Motion::Start(s_motion, s_scroll, Within(s_scroll - v), frames, EaseOut);
                }
                s_touching = false;
                s_cursor.touchFrame = 0;
            }
        }

        const int focus = Focused();
        if (pad.tapped) {
            for (int i = 0; !s_dragged && i < s_count; i++) {
                const Box b = ItemBox(i);
                const float x0 = (float)b.x * kPx, y0 = (float)b.y * kPx;
                if (Takes(s_items[i]) && pad.x >= x0 && pad.x < x0 + (float)b.w * kPx && pad.y >= y0
                    && pad.y < y0 + (float)b.h * kPx && pad.y >= s_area.y && pad.y < s_area.y + s_area.h) {
                    if (i != focus) {
                        s_cursor.Left(focus >= 0 ? Key(s_items[focus].id) : -1);
                        Focus(i);
                    }
                    Use(i);
                    break;
                }
            }
        } else if (pad.down & HidNpadButton_A) {
            Use(focus);
        } else if (pad.down & HidNpadButton_Y) {
            if (Searches() && !s_scanning) {
                Play(s_style.decideClip);
                Search();
                Build();
                Settle();
            } else if (ViewsPassword()) {
                Play(s_style.decideClip);
                ShowPassword();
            }
        } else if (moves & (HidNpadButton_AnyUp | HidNpadButton_AnyDown)) {
            Move((moves & HidNpadButton_AnyUp) ? -1 : 1,
                 !(pad.down & (HidNpadButton_AnyUp | HidNpadButton_AnyDown)));
        } else if (s_view == ViewDetail && (pad.down & (HidNpadButton_AnyLeft | HidNpadButton_AnyRight))) {
            /* Between the settings and the Save button beside them. */
            const bool right = (pad.down & HidNpadButton_AnyRight) != 0;
            const bool onSave = focus >= 0 && s_items[focus].save;
            if (right && !onSave) {
                s_cursor.Left(focus >= 0 ? Key(s_items[focus].id) : -1);
                snprintf(s_beforeSave, sizeof(s_beforeSave), "%s", s_focus);
                snprintf(s_focus, sizeof(s_focus), "save");
                Play(s_style.cursorClip);
            } else if (!right && onSave) {
                s_cursor.Left(Key("save"));
                snprintf(s_focus, sizeof(s_focus), "%s", s_beforeSave);
                Settle();
                Show(Focused(), kPress);
                Play(s_style.cursorClip);
            }
        }
    }

    bool Back()
    {
        if (s_trans != TransNone) {
            return true;
        }
        if (s_popup) {
            ClosePopup();
            Play(s_style.cancelClip);
            return true;
        }
        if (s_view == ViewNetwork) {
            Play(s_style.cancelClip);
            Go(ViewList, "");
            return true;
        }
        if (s_view != ViewDetail) {
            return false;
        }
        Play(s_style.cancelClip);
        if (s_dirty) {
            Say("NetDiscard", FlowDiscard);
        } else {
            Go(s_fromNetwork ? ViewNetwork : ViewList, s_fromNetwork ? "detail" : "");
        }
        return true;
    }

    bool Takes() { return s_view != ViewTest; }

    bool Searches() { return s_open && s_view == ViewList && !s_popup; }

    bool ViewsPassword()
    {
        return s_open && s_view == ViewDetail && !s_popup
               && (strcmp(s_focus, "password") == 0 || strcmp(s_focus, "userPassword") == 0);
    }

    bool Busy() { return s_flow != FlowNone; }

    void Answer(const MenuHostApi *host, const char *button)
    {
        s_host = host;
        const Flow flow = s_flow;
        s_flow = FlowNone;
        if (flow == FlowDns) {
            const int mode = strcmp(button, "us") == 0 ? 1 : strcmp(button, "eu") == 0 ? 2 : 0;
            if (mode) {
                char edit[16];
                snprintf(edit, sizeof(edit), "dnsMode=%d", mode);
                if (!SetText("inetDraft", edit) || !Set("inetSave", 1)) {
                    Say("NetInputError", FlowNotice);
                    return;
                }
                Text("inetSavedId", s_target, sizeof(s_target));
                ReadLists();
            }
            BeginConnect();
        } else if (flow == FlowConnect) { /* Cancel */
            if (s_step != StepStart) {
                Set("inetCancel", 1);
            }
            if (s_fresh && (s_step == StepStart || s_step == StepJoin)) {
                snprintf(s_dropId, sizeof(s_dropId), "%s", s_target);
            }
        } else if (flow == FlowConnected) {
            if (s_after == AfterSignIn) {
                Set("inetSignIn", 1);
            } else if (s_after == AfterPassword) {
                Say("NetPasswordFailure", FlowNotice);
            } else if (s_after == AfterList && s_view == ViewNetwork) {
                Go(ViewList, "");
            }
        } else if (flow == FlowDelete && strcmp(button, "delete") == 0) {
            SetText("inetRemove", s_target);
            if (s_view == ViewNetwork) {
                Go(ViewList, "");
            } else {
                ReadLists();
                Build();
                Settle();
            }
        } else if (flow == FlowDiscard && strcmp(button, "discard") == 0) {
            Go(s_fromNetwork ? ViewNetwork : ViewList, s_fromNetwork ? "detail" : "");
        } else if (flow == FlowSaved) {
            Go(ViewList, "");
        }
    }

} /* namespace S2Network */
