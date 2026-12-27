/* qlaunch-ext (C) 2026 Souldbminer */
/* Licensed under the GPLv2         */

#include "rights.hpp"
#include "app.hpp"
#include "qext.hpp"
#include "titles.hpp"
#include "update.hpp"
#include "plugins/vtitles.hpp"
#include <qlaunch/nro.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <shared/logging.hpp>

namespace {

    constexpr size_t kStackSize = 0x8000;
    constexpr int kPriority = 0x2C;
    constexpr u64 kPollNs = 50'000'000;
    constexpr s32 kMaxRights = 5;

    enum Type : u8 { Type_Application = 1, Type_AddOnContent = 2, Type_Patch = 3, Type_Upgrade = 4 };

    /* Right::flags, named after what qlaunch does with them. */
    constexpr u32 kAvailable = BIT(0);
    constexpr u32 kUnavailable = BIT(1);
    constexpr u32 kAccountOnly = BIT(2);   /* only the asked user may play */
    constexpr u32 kNotReleased = BIT(3);   /* bought before its release */
    constexpr u32 kAssignable = BIT(4);    /* from the server: this system can get it */
    constexpr u32 kAskServer = 0x210;
    constexpr u32 kNotYet = BIT(7);
    constexpr u32 kInconsistent = BIT(18);

    /* ServerRight::reason: why it is not available. */
    constexpr u64 kReasonNoRights = BIT(0);
    constexpr u64 kReasonNeedSystem = BIT(1);
    constexpr u64 kReasonNotReleased = BIT(3);
    constexpr u64 kReasonLimit = BIT(4);
    constexpr u64 kReasonOther = BIT(6);   /* 2819-0102 */
    constexpr u64 kReasonMembership = BIT(7) | BIT(8);
    constexpr u64 kReasonMembershipExtra = BIT(9) | BIT(10); /* another kind; content that needs it is not mentioned */
    constexpr u64 kReasonLent = BIT(12);

    /* Everything GetApplicationRightsOnClient and the server know about. */
    constexpr u32 kAllRights = 0xF;

    constexpr u32 kViewComplete = BIT(9);
    constexpr u32 kViewCard = BIT(26);      /* a virtual game card... */
    constexpr u32 kViewCardKnown = BIT(27); /* ...when this is set */

    /* Commands libnx does not have. */
    constexpr u32 kCmdUsesOnlineLicense = 4032;
    constexpr u32 kCmdUsesOnlineLicense2 = 4104;
    constexpr u32 kCmdUpdateManagementState = 4049;
    constexpr u32 kCmdRequestRights = 0; /* these three: IDynamicRightsInterface */
    constexpr u32 kCmdRequestAssign = 1;
    constexpr u32 kCmdResolve = 28;
    constexpr u32 kCmdAccountAdministrator = 205; /* acc:su */
    constexpr u32 kCmdAccountAvailable = 0;       /* IAdministrator */
    constexpr u32 kCmdAccountLinked = 250;

    struct Right {
        u64 app;
        AccountUid user;
        u32 flags;
        u8 type;
        u8 padding[3];
    };
    static_assert(sizeof(Right) == sizeof(NsApplicationRightsOnClient));

    struct ServerRight {
        Right right;
        u64 reason;
    };
    static_assert(sizeof(ServerRight) == 0x28);

    template <typename T>
    struct List {
        T items[kMaxRights];
        s32 count;

        template <typename Test>
        const T *Find(Test test) const
        {
            const T *found = std::find_if(items, items + count, test);
            return found == items + count ? nullptr : found;
        }
    };

    enum class Card { Unknown, Yes, No };

    alignas(0x1000) u8 s_stack[kStackSize];
    Thread s_thread;
    bool s_threadLive = false;
    std::atomic<int> s_step{ rights::Step_Stop };
    std::atomic<bool> s_cancel{ false };

    u64 s_tid = 0;
    AccountUid s_user{};  /* chosen for this title */
    bool s_skipped = false; /* nobody, where the title allows that */
    AccountUid s_owner{};
    bool s_infoFetched = false, s_resolved = false; /* once per start */
    int s_work = rights::Step_Stop;

    List<Right> s_rights;
    List<ServerRight> s_answer; /* of the server */
    bool s_refused = false;     /* the server or the assignment failed with s_error */

    /* What Screen() does. */
    enum class Pending { None, Decide, Restart, Connection, Error, OtherReason, Membership };
    Pending s_pending = Pending::None;
    Result s_error = 0;
    ErrorContext s_context;
    NifmRequest s_request;
    bool s_requestOpen = false;

    constexpr AccountUid kNobody{};

    int Wait(Pending pending)
    {
        s_pending = pending;
        return rights::Step_Screen;
    }

    int Fail(const char *what, Result rc)
    {
        logging::LogLine("[rights] %016llX: %s rc=0x%X", (unsigned long long)s_tid, what, rc);
        s_error = rc;
        return Wait(Pending::Error);
    }

    /* ---- rights on this system ---- */

    Result ReadRights(const AccountUid &user)
    {
        s_rights = {};
        const Result rc = nsGetApplicationRightsOnClient(reinterpret_cast<NsApplicationRightsOnClient *>(s_rights.items),
                                                         kMaxRights, s_tid, user, kAllRights, &s_rights.count);
        s_rights.count = R_FAILED(rc) ? 0 : std::clamp(s_rights.count, 0, kMaxRights);
        for (s32 i = 0; i < s_rights.count; i++) {
            const Right &right = s_rights.items[i];
            logging::LogLine("[rights] %016llX: %s type %u flags 0x%X", (unsigned long long)s_tid,
                             accountUidIsValid(&user) ? "user" : "system", right.type, right.flags);
        }
        return rc;
    }

    bool Has(u32 flags)
    {
        return s_rights.Find([=](const Right &r) { return (r.flags & flags) != 0; });
    }

    bool Has(Type type, u32 flags)
    {
        return s_rights.Find([=](const Right &r) { return r.type == type && (r.flags & flags) != 0; });
    }

    bool AsksServer(const Right &right)
    {
        return (right.flags & kAskServer) || (right.type != Type_Application && (right.flags & kNotReleased));
    }

    bool AsksServer()
    {
        return s_rights.Find([](const Right &r) { return AsksServer(r); });
    }

    Card CardOf(u64 tid)
    {
        NsApplicationView view{};
        if (R_FAILED(nsGetApplicationView(&view, &tid, 1)) || !(view.flags & kViewCardKnown))
            return Card::Unknown;
        return view.flags & kViewCard ? Card::Yes : Card::No;
    }

    /* The user turned the online license on in the system settings. */
    bool UsesOnlineLicense(const AccountUid &user)
    {
        Service manager;
        if (R_FAILED(nsGetApplicationManagerInterface(&manager)))
            return false;
        bool uses = false;
        for (u32 command : { kCmdUsesOnlineLicense, kCmdUsesOnlineLicense2 }) {
            u8 out = 0;
            if (!uses && R_SUCCEEDED(serviceDispatchInOut(&manager, command, user, out)))
                uses = out & 1;
        }
        serviceClose(&manager);
        return uses;
    }

    bool AnyUserUsesOnlineLicense()
    {
        AccountUid users[ACC_USER_LIST_SIZE] = {};
        s32 count = 0;
        if (R_FAILED(accountListAllUsers(users, ACC_USER_LIST_SIZE, &count)))
            return false;
        return std::any_of(users, users + std::clamp(count, 0, (s32)ACC_USER_LIST_SIZE), UsesOnlineLicense);
    }

    /* ---- the user ---- */

    struct Account {
        bool linked, available;
    };

    /* The Nintendo Account of the user. */
    Account AccountOf(const AccountUid &user)
    {
        Account out = { false, false };
        Service manager, administrator;
        if (R_FAILED(smGetService(&manager, "acc:su")))
            return out;
        Result rc = serviceDispatchIn(&manager, kCmdAccountAdministrator, user,
            .out_num_objects = 1,
            .out_objects = &administrator);
        if (R_SUCCEEDED(rc)) {
            u8 linked = 0;
            rc = serviceDispatchOut(&administrator, kCmdAccountLinked, linked);
            out.linked = R_SUCCEEDED(rc) && (linked & 1);
            out.available = R_SUCCEEDED(serviceDispatch(&administrator, kCmdAccountAvailable));
            serviceClose(&administrator);
        }
        serviceClose(&manager);
        if (R_FAILED(rc))
            logging::LogLine("[rights] cannot read the account (rc=0x%X)", rc);
        return out;
    }

    void PrepareScreen()
    {
        qext_heap_release(); /* applets share our memory pool */
        appletUnlockForeground();
    }

    void ResetUser()
    {
        s_user = s_owner = kNobody;
        s_skipped = false;
    }

    bool HaveUser()
    {
        return s_skipped || accountUidIsValid(&s_user);
    }

    int ListUsers(AccountUid (&users)[ACC_USER_LIST_SIZE])
    {
        s32 count = 0;
        if (R_FAILED(accountListAllUsers(users, ACC_USER_LIST_SIZE, &count)))
            return 0;
        return std::clamp(count, 0, (s32)ACC_USER_LIST_SIZE);
    }

    /* This user plays. The system's screens: sign in again, or link an account the title needs. */
    bool TakeUser(const AccountUid &user, bool needsNetwork)
    {
        const Account account = AccountOf(user);
        if ((account.linked && !account.available) || (needsNetwork && !account.linked)) {
            PrepareScreen();
            PselUiSettings ui;
            pselUiCreate(&ui, PselUiMode_EnsureNetworkServiceAccountAvailable);
            pselUiAddUser(&ui, user);
            const Result rc = pselUiShow(&ui, nullptr);
            logging::LogLine("[rights] account screen rc=0x%X", rc);
            /* Stock goes on after a failed sign-in; software that needs the account cannot. */
            if (R_FAILED(rc) && needsNetwork)
                return false;
        }
        s_user = user;
        return true;
    }

    /* A system with one user does not ask. */
    bool TakeOnlyUser(bool needsNetwork)
    {
        AccountUid users[ACC_USER_LIST_SIZE] = {};
        return HaveUser() || (ListUsers(users) == 1 && TakeUser(users[0], needsNetwork));
    }

    /* ---- decisions ---- */

    /* It can start; rights of one user bind it to that user. */
    int Allow(int step = rights::Step_Launch)
    {
        s_owner = Has(kAccountOnly) ? s_user : kNobody;
        return step;
    }

    /* The title itself is not available. */
    int ExplainTitle()
    {
        if (s_refused)
            return Wait(Pending::Error);

        const ServerRight *answer = s_answer.Find([](const ServerRight &r) {
            return r.right.type == Type_Application && (r.right.flags & kUnavailable);
        });
        const u64 reason = answer ? answer->reason : 0;
        if (reason & kReasonNeedSystem)
            return rights::Step_NeedSystem;
        if (reason & kReasonLent)
            return rights::Step_Lent;
        if (reason & kReasonLimit)
            return rights::Step_LimitExceeded;
        if (reason & kReasonOther)
            return Wait(Pending::OtherReason);
        if (reason & (kReasonMembership | kReasonMembershipExtra))
            return Wait(Pending::Membership);

        if ((reason & kReasonNotReleased) || s_rights.Find([](const Right &r) {
                return r.type == Type_Application && (r.flags & kUnavailable) && (r.flags & kNotReleased);
            }))
            return rights::Step_Undelivered;
        return UsesOnlineLicense(s_user) && CardOf(s_tid) == Card::Yes ? rights::Step_NoLicense : rights::Step_NoRights;
    }

    /* The title is available, but not all of its add-on content and upgrades. */
    int ExplainContent()
    {
        const bool noContent = Has(Type_AddOnContent, kUnavailable), noUpgrade = Has(Type_Upgrade, kUnavailable);
        auto reasonOf = [](Type type) -> u64 {
            const ServerRight *answer = s_refused ? nullptr : s_answer.Find([=](const ServerRight &r) {
                return r.right.type == type && (r.right.flags & kUnavailable);
            });
            return answer ? answer->reason | BIT(31) : 0; /* bit 31: there is an answer */
        };
        const u64 content = reasonOf(Type_AddOnContent), upgrade = reasonOf(Type_Upgrade), both = content | upgrade;

        /* What is not out yet is not mentioned. */
        constexpr u64 kKnown = kReasonNoRights | kReasonNeedSystem | kReasonLimit | kReasonOther | kReasonMembership;
        auto early = [](u64 reason) {
            return !reason || ((reason & kReasonNotReleased) && !(reason & (kKnown | kReasonMembershipExtra | kReasonLent)));
        };
        auto pending = [](Type type) {
            return s_rights.Find([=](const Right &r) {
                return r.type == type && (r.flags & kUnavailable) && (r.flags & (kNotYet | kNotReleased));
            }) != nullptr;
        };
        if (both && early(content) && early(upgrade))
            return Allow();
        if ((!noContent || pending(Type_AddOnContent)) && (!noUpgrade || pending(Type_Upgrade)))
            return Allow();
        if (both & kReasonNeedSystem)
            return Allow(rights::Step_ContentNeedSystem);
        if (both & kReasonLent)
            return Allow(content & kReasonLent ? rights::Step_ContentLent : rights::Step_UpgradeLent);
        if (!(content & kKnown) && (content & kReasonMembershipExtra))
            return Allow();
        const Account account = AccountOf(s_user);
        if (!account.linked || !account.available)
            return Allow();

        if (!UsesOnlineLicense(s_user) || CardOf(s_tid) != Card::Yes)
            return Allow(rights::Step_ContentNoRights);
        return Allow(noContent && noUpgrade ? rights::Step_ContentUpgradeNoLicense
                     : noContent ? rights::Step_ContentNoLicense : rights::Step_UpgradeNoLicense);
    }

    /* After everything that could be asked was asked. */
    int Conclude()
    {
        if (!Has(Type_Application, kAvailable))
            return ExplainTitle();
        if (Has(Type_AddOnContent, kUnavailable) || Has(Type_Upgrade, kUnavailable))
            return ExplainContent();
        return Allow();
    }

    /* Whether the server has to be asked for the chosen user. */
    int CheckUser(Card card)
    {
        const Result rc = ReadRights(s_user);
        if (R_FAILED(rc))
            return Fail("rights of the user", rc);
        if (!AsksServer())
            return Conclude();
        return card == Card::Yes && UsesOnlineLicense(s_user) ? rights::Step_CheckLicense : rights::Step_CheckRights;
    }

    int Decide()
    {
        const Card card = CardOf(s_tid);
        if (card == Card::Unknown && !s_infoFetched)
            return rights::Step_CheckInfo;

        const bool needsNetwork = app::NeedsUser(s_tid).network;
        if (card != Card::Yes)
            return TakeOnlyUser(needsNetwork) ? CheckUser(card) : rights::Step_ChooseUser;

        /* A virtual game card starts with the online license of the user, or when it is loaded here. */
        if (AnyUserUsesOnlineLicense()) {
            if (!TakeOnlyUser(needsNetwork))
                return rights::Step_ChooseUser;
            if (UsesOnlineLicense(s_user))
                return CheckUser(card);
        }
        const Result rc = ReadRights(kNobody);
        if (R_FAILED(rc))
            return Fail("rights of the system", rc);
        return Has(Type_Application, kUnavailable) ? rights::Step_NoCard : Allow();
    }

    int Evaluate()
    {
        s_owner = kNobody;
        s_answer = {};
        s_refused = false;
        s_error = 0;
        s_context = {};

        NsApplicationView view{};
        if (R_FAILED(nsGetApplicationView(&view, &s_tid, 1)))
            return rights::Step_Launch; /* the start itself reports it */
        const Result rc = ReadRights(kNobody);
        if (R_FAILED(rc))
            return Fail("rights of the system", rc);

        if (Has(kInconsistent) && !s_resolved)
            return rights::Step_Resolve;
        if (!Has(kUnavailable))
            return rights::Step_Launch;
        logging::LogLine("[rights] %016llX: not all available, view 0x%X", (unsigned long long)s_tid, view.flags);
        if (!(view.flags & kViewComplete) || AsksServer() || Has(kNotYet))
            return Decide();
        return Has(Type_Application, kAvailable) ? rights::Step_Launch : rights::Step_CannotStart;
    }

    /* ---- work ---- */

    /* The request keeps the connection up while the work needs it. */
    Result Connect()
    {
        Result rc = nifmCreateRequest(&s_request, true);
        if (R_FAILED(rc))
            return rc;
        s_requestOpen = true;

        rc = nifmRequestSubmit(&s_request);
        while (R_SUCCEEDED(rc) && !s_cancel) {
            NifmRequestState state = NifmRequestState_Invalid;
            rc = nifmGetRequestState(&s_request, &state);
            if (R_FAILED(rc) || state == NifmRequestState_Available)
                return rc;
            if (state != NifmRequestState_OnHold)
                return nifmGetResult(&s_request);
            svcSleepThread(kPollNs);
        }
        return rc;
    }

    void Disconnect()
    {
        if (s_requestOpen)
            nifmRequestClose(&s_request);
        s_requestOpen = false;
    }

    /* Waits for a system task; false when the work was cancelled first. */
    template <typename Task>
    bool WaitFor(Task &task, Result (*wait)(Task *, u64))
    {
        while (!s_cancel) {
            if (R_SUCCEEDED(wait(&task, kPollNs)))
                return true;
        }
        return false;
    }

    Result Finish(AsyncResult &task, Event &event, Handle handle)
    {
        eventLoadRemote(&event, handle, false);
        Result rc = 0;
        if (WaitFor(task, asyncResultWait)) {
            rc = asyncResultGet(&task);
            if (R_FAILED(rc))
                asyncResultGetErrorContext(&task, &s_context);
        }
        asyncResultClose(&task);
        return rc;
    }

    /* A command that takes the title and answers when it is done. */
    Result RunCommand(Result (*open)(Service *), u32 command)
    {
        Service service;
        Result rc = open(&service);
        if (R_FAILED(rc))
            return rc;
        AsyncResult task{};
        Handle event = INVALID_HANDLE;
        rc = serviceDispatchIn(&service, command, s_tid,
            .out_num_objects = 1,
            .out_objects = &task.s,
            .out_handle_attrs = { SfOutHandleAttr_HipcCopy },
            .out_handles = &event);
        if (R_SUCCEEDED(rc))
            rc = Finish(task, task.event, event);
        serviceClose(&service);
        return rc;
    }

    /* What the server says about the title for the chosen user. */
    Result AskServer(Service &service)
    {
        const struct {
            u32 flags;
            u32 padding;
            u64 app;
            AccountUid user;
        } in = { kAllRights, 0, s_tid, s_user };

        AsyncValue task{};
        Handle event = INVALID_HANDLE;
        Result rc = serviceDispatchIn(&service, kCmdRequestRights, in,
            .out_num_objects = 1,
            .out_objects = &task.s,
            .out_handle_attrs = { SfOutHandleAttr_HipcCopy },
            .out_handles = &event);
        if (R_FAILED(rc))
            return rc;
        eventLoadRemote(&task.event, event, false);

        if (WaitFor(task, asyncValueWait)) {
            u64 size = 0;
            rc = asyncValueGetSize(&task, &size);
            size = std::min<u64>(size, sizeof(s_answer.items));
            if (R_SUCCEEDED(rc) && size > 0)
                rc = asyncValueGet(&task, s_answer.items, size);
            if (R_FAILED(rc))
                asyncValueGetErrorContext(&task, &s_context);
            else
                s_answer.count = (s32)(size / sizeof(ServerRight));
        }
        asyncValueClose(&task);

        for (s32 i = 0; i < s_answer.count; i++) {
            const ServerRight &answer = s_answer.items[i];
            logging::LogLine("[rights] %016llX: server type %u flags 0x%X reason 0x%llX", (unsigned long long)s_tid,
                             answer.right.type, answer.right.flags, (unsigned long long)answer.reason);
        }
        return rc;
    }

    /* Give this system the rights the server offered. */
    Result AssignRights(Service &service)
    {
        AsyncResult task{};
        Handle event = INVALID_HANDLE;
        Result rc = serviceDispatch(&service, kCmdRequestAssign,
            .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
            .buffers = { { s_answer.items, (size_t)s_answer.count * sizeof(ServerRight) } },
            .out_num_objects = 1,
            .out_objects = &task.s,
            .out_handle_attrs = { SfOutHandleAttr_HipcCopy },
            .out_handles = &event);
        return R_FAILED(rc) ? rc : Finish(task, task.event, event);
    }

    int CheckOnServer()
    {
        Service service;
        Result rc = nsGetDynamicRightsInterface(&service);
        if (R_FAILED(rc))
            return Fail("rights interface", rc);

        bool assigned = false;
        rc = AskServer(service);
        if (R_FAILED(rc)) {
            s_answer.count = 0;
        } else if (!s_cancel && s_answer.Find([](const ServerRight &r) { return (r.right.flags & kAssignable) != 0; })) {
            rc = AssignRights(service);
            assigned = R_SUCCEEDED(rc);
            logging::LogLine("[rights] %016llX: assign rc=0x%X", (unsigned long long)s_tid, rc);
        }
        serviceClose(&service);
        if (s_cancel)
            return rights::Step_Stop;

        /* A failure only counts when the title is not available without it either. */
        s_refused = R_FAILED(rc);
        if (s_refused)
            Fail("server", rc);
        rc = ReadRights(assigned ? s_user : kNobody);
        if (R_FAILED(rc))
            return Fail("rights after the server", rc);
        return Conclude();
    }

    int Work()
    {
        Result rc = Connect();
        if (s_cancel)
            return rights::Step_Stop;
        if (R_FAILED(rc)) {
            Fail("connect", rc);
            s_pending = Pending::Connection;
            const bool asksForTitle = s_rights.Find([](const Right &r) { return r.type == Type_Application && AsksServer(r); });
            if (!Has(Type_Application, kAvailable) || asksForTitle || s_work == rights::Step_Resolve)
                return rights::Step_Screen;
            return Allow(s_work == rights::Step_CheckInfo ? rights::Step_InfoOffline : rights::Step_ContentOffline);
        }

        switch (s_work) {
        case rights::Step_CheckInfo:
            rc = RunCommand(nsGetApplicationManagerInterface, kCmdUpdateManagementState);
            s_infoFetched = true;
            break;
        case rights::Step_Resolve:
            rc = RunCommand(nsGetDynamicRightsInterface, kCmdResolve);
            s_resolved = true;
            break;
        default:
            return CheckOnServer();
        }
        if (s_cancel)
            return rights::Step_Stop;
        if (R_FAILED(rc))
            return Fail(s_work == rights::Step_Resolve ? "resolve" : "information", rc);
        return Wait(s_work == rights::Step_Resolve ? Pending::Restart : Pending::Decide);
    }

    void Main(void *)
    {
        const int next = Work();
        if (s_pending != Pending::Connection || next == rights::Step_Stop)
            Disconnect(); /* the connection screen needs the request that failed */
        s_step = next;
    }

    void Join()
    {
        if (s_threadLive) {
            threadWaitForExit(&s_thread);
            threadClose(&s_thread);
            s_threadLive = false;
        }
        Disconnect();
    }

    int Next(int step)
    {
        if (step == rights::Step_CheckRights || step == rights::Step_CheckLicense || step == rights::Step_CheckInfo
            || step == rights::Step_Resolve)
            s_work = step;
        logging::LogLine("[rights] %016llX: step %d", (unsigned long long)s_tid, step);
        s_step = step;
        return step;
    }

} // namespace

namespace rights {

    bool IsAvailable(u64 tid)
    {
        if (hosversionBefore(6, 0, 0))
            return true;
        NsApplicationRightsOnClient list[kMaxRights];
        s32 count = 0;
        const Result rc = nsGetApplicationRightsOnClient(list, kMaxRights, tid, kNobody, kAllRights, &count);
        return R_SUCCEEDED(rc) && std::any_of(list, list + std::clamp(count, 0, kMaxRights), [](const auto &item) {
            const Right &right = reinterpret_cast<const Right &>(item);
            return right.type == Type_Application && (right.flags & kAvailable) && !(right.flags & kUnavailable);
        });
    }

    int Begin(u64 tid)
    {
        if (s_step == Step_Running)
            return Step_Stop;
        Join();
        s_tid = tid;
        ResetUser();
        s_infoFetched = s_resolved = false;
        s_pending = Pending::None;
        if (titles::IsVirtual(tid)) {
            u64 donor = 0;
            char path[kNroPathSize];
            const bool homebrew = vtitles::DonorOf(tid, donor) && vtitles::NroOf(tid, path, sizeof(path)) >= 0;
            return s_step = homebrew && !nro::CanLaunch(donor) ? Step_NoDonor : Step_Launch;
        }
        if (!update::HasProgram(tid))
            return Next(Step_NotInstalled);
        if (hosversionBefore(6, 0, 0))
            return s_step = Step_Launch;
        return Next(Evaluate());
    }

    int Run()
    {
        if (s_step == Step_Running)
            return Step_Running;
        Join();
        s_cancel = false;
        s_pending = Pending::None;
        s_context = {};
        s_step = Step_Running;

        Result rc = threadCreate(&s_thread, Main, nullptr, s_stack, sizeof(s_stack), kPriority, -2);
        if (R_SUCCEEDED(rc)) {
            s_threadLive = true;
            rc = threadStart(&s_thread);
            if (R_FAILED(rc)) {
                threadClose(&s_thread);
                s_threadLive = false;
            }
        }
        if (R_FAILED(rc))
            s_step = Fail("thread", rc);
        return s_step;
    }

    int Poll()
    {
        return s_step;
    }

    void Cancel()
    {
        s_cancel = true;
    }

    int Screen()
    {
        if (s_step == Step_Running)
            return Step_Running;
        const Pending pending = s_pending;
        s_pending = Pending::None;

        switch (pending) {
        case Pending::Decide:
            Join();
            return Next(Decide());
        case Pending::Restart:
            Join();
            return Next(Evaluate());

        case Pending::Connection: {
            PrepareScreen();
            const Result rc = nifmLaHandleNetworkRequestResult(&s_request);
            logging::LogLine("[rights] connection screen rc=0x%X", rc);
            Join();
            return Next(R_SUCCEEDED(rc) ? s_work : (int)Step_Stop);
        }
        case Pending::Error:
            PrepareScreen();
            errorResultShow(s_error, true, s_context.type != ErrorContextType_None ? &s_context : nullptr);
            break;
        case Pending::OtherReason:
            PrepareScreen();
            errorCodeShow(errorCodeCreate(2819, 102), true, nullptr);
            break;
        case Pending::Membership: {
            PrepareScreen();
            PselUiSettings ui;
            pselUiCreate(&ui, PselUiMode_LicenseRequirementsForNetworkService);
            pselUiAddUser(&ui, s_user);
            const Result rc = pselUiShow(&ui, nullptr);
            logging::LogLine("[rights] membership screen rc=0x%X", rc);
            Join();
            return Next(R_SUCCEEDED(rc) ? Evaluate() : (int)Step_Stop);
        }
        default:
            break;
        }
        Join();
        return Next(Step_Stop);
    }

    int UserNeeded(u64 tid)
    {
        if (s_step == Step_ChooseUser && tid == s_tid)
            return 1; /* the check needs somebody */
        if (s_step == Step_Running || titles::IsVirtual(tid))
            return 0;
        Join();
        if (tid != s_tid) {
            s_tid = tid;
            ResetUser();
        }
        /* The check only asks when rights depend on the user, which they mostly do not for a game card. */
        const app::UserNeed need = app::NeedsUser(tid);
        if (!need.user || TakeOnlyUser(need.network))
            return 0;
        return need.optional ? 2 : 1;
    }

    int ChooseUser(u64 tid, int userIndex)
    {
        if (s_step == Step_Running || tid != s_tid)
            return Step_Stop;
        Join();
        const bool checking = s_step == Step_ChooseUser;
        if (userIndex < 0) {
            if (checking)
                return Next(Step_Stop);
            s_skipped = true;
            return s_step = Step_Launch;
        }
        AccountUid users[ACC_USER_LIST_SIZE] = {};
        if (userIndex >= ListUsers(users) || !TakeUser(users[userIndex], app::NeedsUser(tid).network))
            return Next(Step_Stop);
        return Next(checking ? Decide() : (int)Step_Launch);
    }

    void CreateUser()
    {
        PrepareScreen();
        const Result rc = pselShowUserCreator();
        logging::LogLine("[rights] add user screen rc=0x%X", rc);
    }

    bool TakeUsers(u64 tid, AccountUid &user, AccountUid &owner)
    {
        owner = kNobody;
        if (s_step != Step_Running)
            Join();
        if (tid != s_tid || !HaveUser())
            return false;
        user = s_user;
        owner = s_owner;
        return true;
    }

} // namespace rights
