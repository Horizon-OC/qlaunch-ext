# Undocumented IPC

System commands and data that libnx does not wrap or describe, found by reading the Switch 2 qlaunch.
Commands libnx already has are not listed.

The names are ours: they say what qlaunch uses the command for. Ids marked "stock" were read from qlaunch's own
command stubs. "Console" means a call by the loader succeeded on a real console.

| Interface | Id | Name | Id from | Tried on console |
| --- | --- | --- | --- | --- |
| `IApplicationManagerInterface` | 1313 | CleanUpAfterDelete | stock | no |
| | 2354 | PrioritizeDownload | stock | not confirmed |
| | 2369 | ListCancellableDownloads | stock | not confirmed |
| | 4032 | UsesOnlineLicense | stock | not confirmed |
| | 4049 | UpdateManagementState | stock | not confirmed |
| | 4053 | FinishDelete | stock | no |
| | 4104 | UsesOnlineLicense2 | stock | not confirmed |
| `IDynamicRightsInterface` | 0 | RequestRights | stock | yes |
| | 1 | RequestAssignRights | stock | yes |
| | 28 | ResolveRightsInconsistency | stock | not confirmed |
| `bcat:u` | 0 | CreateBcatService | stock | no |
| `IBcatService` | 30201 | UnregisterTask | stock | no |
| | 30202 | BlockTask | stock | no |
| | 30203 | UnblockTask | stock | no |
| `lcs` | 0 to 41, 2000, 2001 | see below | stock | not on Switch 1 |
| `acc:su` | 3 | ListOpenUsers | stock | not confirmed |
| `acc:su` | 205 | GetAdministrator | loader | fails, see below |
| `IAdministrator` | 0 | CheckAvailability | loader | fails, see below |
| | 250 | IsLinked | loader | fails, see below |
| `IGeneralService` (nifm) | 2 | CreateScanRequest | loader | not confirmed |
| | 10 | RemoveNetworkProfile | loader | not confirmed |
| | 47 | GetScanData | loader | not confirmed |
| `IScanRequest` | 0, 2, 3 | Submit, GetResult, GetEvent | loader | not confirmed |

## ns: `IApplicationManagerInterface`

Session: `nsGetApplicationManagerInterface`.

### 2354 PrioritizeDownload

Moves downloads to the front of the queue ("Download This Software First").

- In: buffer of `u64` title ids (`HipcMapAlias | In`)
- Out: nothing

### 2369 ListCancellableDownloads

Lists the titles whose download can be cancelled.

- In: `bool probe`
- Out: `s32 count`, buffer of `u64` title ids (`HipcMapAlias | Out`)

qlaunch sets `probe` and passes room for 2 titles when it only wants to know whether there are several: a count of 2
means yes. "Cancel All" calls it without `probe` and cancels every title it returns.

### 4032 and 4104 UsesOnlineLicense

Whether the user turned on the online license for virtual game cards.

- In: `AccountUid`
- Out: `bool`

Both have the same signature. The loader counts the setting as on when either answers yes. How the two differ is not known.

### 4049 UpdateManagementState

Gets the virtual game card information of a title from the server. Needed when flag 27 of its view is not set.

- In: `u64` title id
- Out: `IAsyncResult`, copy handle of its event

Needs an internet connection request (nifm) that stays open until it is done.

### 4053 FinishDelete and 1313 CleanUpAfterDelete

- In, out: nothing

"Delete Software" in stock:

1. Delete the BCAT saves of the title, see [bcat](#bcat).
2. Delete its cache saves in the `User` space, and in `SdUser` when `CheckSdCardMountStatus` succeeds.
3. To keep the icon: `DeleteApplicationEntity` (4), and nothing more.
4. Otherwise `DeleteApplicationCompletely` (5). If that succeeds, 4053 and then 1313.

qlaunch aborts when 4053 fails, and ignores the result of 1313. What they do inside ns is not known.

## ns: `IDynamicRightsInterface`

Session: `nsGetDynamicRightsInterface`. All three need an internet connection request that stays open.

### 0 RequestRights

Asks the server what a user may play.

```c
struct In {
    u32 flags;     /* kinds of content; 0xF is all */
    u32 padding;
    u64 title_id;
    AccountUid user;
};
```

- Out: `IAsyncValue`, copy handle of its event. The value is an array of `ServerRight`.

```c
struct ServerRight { /* 0x28 */
    NsApplicationRightsOnClient right;
    u64 reason;
};
```

| Bit of `reason` | Why it is not available |
| --- | --- |
| 0 | no rights |
| 1 | needs a system update |
| 3 | not released yet |
| 4 | used on too many systems |
| 6 | other; stock shows error 2819-0102 |
| 7, 8 | needs a membership |
| 9, 10 | needs another kind of membership |
| 12 | the virtual game card is lent out |

### 1 RequestAssignRights

Gives this system the rights the server offered. Used when an entry has flag 4.

- In: buffer with the `ServerRight` array from command 0 (`HipcMapAlias | In`)
- Out: `IAsyncResult`, copy handle of its event

### 28 ResolveRightsInconsistency

Used when a right has flag 18. Afterwards the whole check starts over.

- In: `u64` title id
- Out: `IAsyncResult`, copy handle of its event

## bcat

qlaunch stops the background task of a title before it deletes the BCAT save, so that nothing writes to it meanwhile.

1. `bcat:u` 0 CreateBcatService. In: `u64` 0, sends the process id. Out: `IBcatService`.
2. 30202 BlockTask
3. Delete the save (`fs`).
4. 30201 UnregisterTask
5. 30203 UnblockTask, also when a step before it failed

The last three commands take the `u64` title id and return nothing.

## lcs: Match Version with Local Users

Only on Switch 2. The module `lrp` (`040000000000004D`, 20.1.0+) hosts it. Switch 1 has no `010000000000004D`, so a
menu there has to do this work itself on top of `ldn` and `ns` (`RequestSendApplication`, `RequestReceiveApplication`).

`IServiceCreator` gives an `IService` with commands 0 to 41, 2000 and 2001. What each one does is not known yet.
From the stubs:

| Id | Size |
| --- | --- |
| 2, 26 | one struct of 0xF0 bytes |
| 12, 14, 41 | one struct of 0x400 bytes |
| 31, 32 | one struct of 0x200 bytes |
| 4 | array, 0x90 bytes an entry |
| 9 | array, 0x20 bytes an entry |
| 25 | array, 0xF0 bytes an entry |

## acc

| Session | Id | In | Out |
| --- | --- | --- | --- |
| `acc:su` | 205 GetAdministrator | `AccountUid` | `IAdministrator` |
| `IAdministrator` | 0 CheckAvailability | | nothing; success means the account can be used |
| `IAdministrator` | 250 IsLinked | | `bool`: linked to a Nintendo Account |

**Not working yet.** On console the read ends with 0xF601 (2001-0123, session closed). It comes from 205 or 250; the
log does not say which. The arguments, or the access of the loader, may be wrong.

### 3 ListOpenUsers

The users that the running software has open; the balloon on its tile shows their pictures. Stock uses `acc:su`. In the
first console test `acc:u1` gave no error, but no user was shown. When the list is empty the loader takes the user it started the
software with, if the software needs one (`startup_user_account`); stock does not do that.

| | |
| --- | --- |
| Out buffer | `AccountUid[8]`, HIPC pointer; unused entries are zero |

## nifm: scanning for networks

1. `IGeneralService` 2 CreateScanRequest. Out: `IScanRequest`.
2. `IScanRequest` 0 Submit.
3. `IScanRequest` 3 GetEvent. Out: copy handle. Wait for it.
4. `IScanRequest` 2 GetResult. The result code is the result of the scan.
5. `IGeneralService` 47 GetScanData (19.0.0+). Out: `u32 count`, buffer (`HipcMapAlias | Out`).

The layout of an entry in that buffer is not known. The loader saves it to `sdmc:/qlaunch-ext/wifi-scan-raw.bin`.

`IGeneralService` 10 RemoveNetworkProfile takes the 16-byte uuid of a saved network.

## Library applet: save data transfer

Only on Switch 2. "Transfer Your Save Data" starts applet `0x01800026`: applet 0x26, with the screen in the byte at
bit 16. The `am` of Switch 2 maps 0x16, 0x25, 0x26 and 0x28 to its settings applet, `040000000000100E`.

Switch 1 has no `010000000000100E`: its settings, with the save data transfer, are a part of qlaunch. On 23.6.0 the
applet is created and started without an error, and ends at once.

- In: common arguments with version 0, then a storage with the `u64` title id

qlaunch also starts `0x01810026` and `0x01820026`; those screens were not looked at.

## Data that libnx leaves open

### `NsApplicationView`

| Bit of `flags` | Meaning |
| --- | --- |
| 0 | valid |
| 4 | has a record |
| 5 | downloading |
| 6 | game card title |
| 7 | the game card is inserted |
| 8 | has a program |
| 9 | the view is complete |
| 10 | installed |
| 13 | needs attention |
| 17 | installing an update |
| 25 | the virtual game card is loaded here |
| 26 | is a virtual game card; only when bit 27 is set |
| 27 | bit 26 is known |
| any of `0x8104C000` | downloaded, waits until the software closes |

With an update waiting, a low byte of 5 in `unk_x24` means the system needs an update first.

`+0x10` (download) and `+0x30` (installation) hold the same block:

```c
struct Transfer { /* 0x20 */
    s64 done, total;
    s32 unknown;
    u8 error;      /* 0 is none; while installing only 2 and 3 are errors */
    u8 running;    /* 0 while it waits */
    u8 first;      /* 1 at the front of the queue; downloads only */
    u8 padding;
    s64 ns_left;   /* qlaunch shows no time above 0x476B081E7FFF */
};
```

### `NsApplicationRightsOnClient`

`+0x18` is one `u32` of flags, and `+0x1C` a `u8` type: 1 application, 2 add-on content, 3 update, 4 upgrade pack.

| Bit of the flags | Meaning |
| --- | --- |
| 0 | available |
| 1 | not available |
| 2 | only for the user that was asked for |
| 3 | bought before its release |
| 4 | from the server: this system can get it |
| 4, 9 | on this system: ask the server |
| 7 | not certain yet; also leads to a check |
| 18 | inconsistent, see command 28 |

### Results

| Result | From | Meaning |
| --- | --- | --- |
| 2016-0120 | `RequestUpdateApplication2` | already up to date |
| 2016-0130 | `RequestUpdateApplication2` | already downloading |
| 2016-0172 to 0175 | `CheckApplicationLaunchVersion` | qlaunch starts the software anyway |
