> **File name** `CCP1.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-desktop\plugins\cody-codex-plugin\protocol\CCP1.md`<br>
> **Path relative to the repository root** `cody-desktop/plugins/cody-codex-plugin/protocol/CCP1.md`

<img src="https://raw.githubusercontent.com/umbertotechnopreneur/VibeWare/main/Branding/vibeware-logo.png" alt="VibeWare floppy logo" width="72">

# CCP1 local pairing protocol

## vNext version boundary

[Cody state protocol 1](CODY_STATE_V1.md) defines the `CODY-NEXT-02` replacement
for multi-chat domain synchronization, with its JSON schema, examples and bounded
authenticated transport. The broker and paired vNext firmware use CCP2 for
that state stream. CCP1 continues to own commissioning and companion services,
including the separate followed-chat projection. The state stream has its own
session, generation, coverage and evidence freshness.

## Supported activity contract

The responder accepts only `activity=5` when activity is advertised, with
`events=3` for the current event extension. Activity capabilities 1, 2 and 4 are
rejected before challenge admission; their project shortening, optional-title
branches and older activity authentication domains were removed. A presence-only
FIND advertises no activity and remains a separate current capability, not a
version downgrade. Current activity always sends description, branch and the
complete title observation, plus TECH from the same source projection.

CCP1 connects one physical Cody device to one local Cody's Codex Plugin (CCP)
runtime. It provides bounded UDP commissioning, liveness, selected chat
activity and semantic question/answer exchange. When speech is enabled, it also
transports the selected final assistant answer as encrypted text; it does not
transport full chat transcripts or audio.

## Activity and event wire format

Current source uses the [host encoder/decoder](../mcp/ccp_interactions.py),
[firmware decoder](../../../../cody-device/components/LUNASHELL_platform/src/network/LUNASHELL_codex_events.cpp)
and [authenticated envelope owner](../mcp/ccp_server.py). Pairing and the fresh
READY/COMMITTED handshake retain their existing contract.

```text
CCP1|FIND|device=<12hex>|pc=<32hex>|nonce=<32hex>|activity=5|events=3|current=<32hex>|state=<device-state>|event_select=<32hex>|speech=<0 or 1>|speech_ack=<- or event-id:index>|proof=<64hex>
HMAC input: find-events-activity-speech-v1|<device>|<pc>|<nonce>|<current>|<state>|<event_select>|<speech>|<speech_ack>
```

`event_select` is all zeroes unless explicitly opening a pending Notifications row.
Selection is allowed from `state=none` or an unanswered `state=pending`; it neither changes the followed
chat nor answers a question. A sending/received reply and an unacknowledged
terminal result retain ownership. Multiple independently owned questions may
queue, with up to two pending summaries visible at once. An eligible question or notice opens
in arrival order. Closing an item from history can send a signed `state=parked` for its exact
ID. Different native chats retain separate notices.
An authenticated `EVENTACK state=dismissed` retires only the published
informational notice, never a question or an answer.

ACTIVITY appends `title`, `titlestate`, `titleage` after `branch`, before `proof`.
Its HMAC domain is `activity-v3`, covering device, pc, nonce, chat, revision,
phase, project, description, branch and those three title fields in that order.
The exact native title is at most 255 printable ASCII bytes, hex encoded; its
state is `current`, `unavailable`, `unsupported` or `error`. Invalid title/age
fields are `-`; a current title retains its source age and 45-second lease.
TECH remains `technical-v2`. EVENT, REPLY, REPLYACK and EVENTACK retain the
`event`, `reply`, `reply-ack` and `event-ack` domains and envelope field order
documented below; only the negotiated FIND domain changes.

EVENT binary **schema 4** starts with `u8 version=4`. Its ordered fields through
`total` are specified under Event transport below. Current limits and queue fields:

| Field | Current schema 4 contract |
| --- | --- |
| kind | Existing IDs unchanged: 1 Notice, 2 Question, 3 ApprovalOnPc, 4 PrPending, 5 ChecksRunning, 6 ChecksFailed, 7 ChecksPassed; appended 8 ReplyReady |
| context / title / body | Length-prefixed printable ASCII: 0..24 / 1..24 / 1..63 bytes; ApprovalOnPc body alone allows 1..255 |
| choices | Question only, exactly 2 or 3; each ID 1..12, label 1..63, detail 1..255 ASCII bytes, followed by the unchanged u8 tone |
| selected_id / failures / progress | Existing identity, at-most-six 48-byte failure names and big-endian u16 count rules remain unchanged |
| pending_question_count | Appended after `total`: u8, 0..128 outstanding questions; zero for nonquestions |
| pending_entry_count | Next u8, 0..2 and no greater than the question count; zero for nonquestions |
| pending entries | Each has length-prefixed nonzero 32-lowercase-hex request ID, context 0..24 and title 1..24 ASCII bytes; IDs are unique |
| origin_title | After pending entries: length-prefixed 0..255 printable ASCII bytes from the admitted origin; never inferred from project context |
| status | Next: length-prefixed 0..63 printable ASCII bytes for advisory/source status, separate from origin and immutable event content |

Schema 4 admits at most **1,728 binary bytes / 3,456 lowercase hexadecimal
characters**. Datagram caps are **EVENT 4,096**, **ACTIVITY and INBOX 2,048**, **TECH 1,024**
and **512 bytes for other packets**. There is no fragmentation or silent text
truncation; older wire schemas, unknown kinds and contradictory/trailing fields are rejected.

### Typed PC alert capability

Only a PC `Notice` with an explicit severity uses EVENT schema 6. Its bytes are
the schema 4 fields with version byte 6 and one appended severity byte: 1
information, 2 warning, 3 critical. Unknown values and severity on any other kind
are invalid. Monitor rules supply their configured level; OS app notifications
with no explicit level default to information. Ordinary notices and other events
retain their established schemas.

After COMMITTED, the device advertises `PCALERTCAP` with fields `device`, `pc`,
`nonce`, `cap=1`, `proof`; HMAC input is `pc-alert-cap-v1|<device>|<pc>|<nonce>|1`.
The broker verifies the active key, fresh committed peer, endpoint and exact
heartbeat nonce. A previous nonce never authorizes schema 6. Before the
advertisement, typed alerts are filtered from EVENT and INBOX without degradation;
they remain in the authenticated notification checkpoint.

When a typed PC alert may be selected, the broker waits up to 1.6 seconds for
capability before publishing the nonce's single EVENT. Authenticated capability
permits schema 6; at timeout, the EVENT uses only legacy-compatible tickets.
An active question or a selected ordinary event can be sent immediately. Capability after fallback never creates a second EVENT.

After valid capability the broker sends signed `PCALERTACK` with fields `device`, `pc`,
`nonce`, `status`, `proof`; its HMAC input is
`pc-alert-ack-v1|<device>|<pc>|<nonce>|<status>`. Status `sent` means the v6
datagram was handed to the socket, `ordinary` refers to the first ordinary EVENT,
and `none` means no event is selected. It never attests device display. A
duplicate capability receives the same ACK without replaying an EVENT. Firmware
must tolerate UDP reordering and must reject stale-nonce packets. The broker
filters unsupported typed alerts from the queue without blocking other tickets.

`ReplyReady=8` is native-lifecycle-only: the first genuine accepted chat `Stop`
may enqueue it once per turn; public notification tools cannot manufacture it.
Its title is `Chat waiting`; `origin_title` retains the complete current native
chat title up to 255 ASCII bytes. Its compact body retains the title only when
it fits 63 bytes, otherwise `Open Codex to read the reply`. The existing
title owner performs one exact read-only index lookup for an eligible physical
recipient, with session/turn/checkout revalidation and no focus change. This
event carries no choices or check progress and never implies task
success. Native approvals continue on the PC.

A physical receiver negotiating compact profile 2 can display the user's message
and the final answer from that same completed native turn. The originating chat
remains in the ordinary reply metadata. Preview text is held in memory for at
most an hour. A restart or absent hook field can leave one or both excerpts
unavailable. Each field contains at most 128 printable ASCII display bytes.

A ReplyReady with a preview uses binary schema 7. Its schema-4 fields are
followed by the preview plaintext length (big-endian u16), a random 12-byte
IV, the ciphertext, and a 16-byte AES-256-GCM tag. The plaintext contains
a flags byte (bit 0 for truncated prompt and bit 1 for truncated answer),
two one-byte lengths, then the prompt and answer. At least one excerpt is
present. The key is HMAC-SHA256 of the active link key over ASCII
`cody-reply-preview-v1|<device>`. GCM associated data appends `|<event-id>`
to that domain. The enclosing authenticated EVENT binds the whole packet
to the current heartbeat. When speech is enabled, its independent encrypted
schema-5 trailer can follow the preview.

For a physical paired recipient whose authenticated FIND advertises `speech=1`
(sounds and Synth Voice enabled), the broker asks its existing configured
App Server owner for the exact hook thread and turn. It requires a completed
turn and one uniquely identified `agentMessage` with `phase=final_answer`;
titles, commentary, other turns and ambiguous results are never substituted.
The broker does not start an App Server for this lookup. An unavailable owner,
unsupported API, invalid content or excessive size produces the visible notice
`Voice unavailable; open Codex` in `status`, preserving the originating chat. Newlines and tabs become spaces, unsupported
controls are rejected, and the complete response is divided on UTF-8 boundaries
into at most 64 segments of at most 400 bytes, without truncation. Reply text is
held only in memory and is discarded on opt-out, expiry or broker restart.

An opted-in ReplyReady carrying text uses EVENT binary schema 5. The normal
schema 4 fields are followed by big-endian u16 segment index, total and plaintext
byte count, a random 12-byte IV, ciphertext and 16-byte AES-256-GCM tag. Index is
zero-based and the count is 1..64. The AES key is HMAC-SHA256 of the active link
key over ASCII `cody-reply-speech-v1|<device>`; AAD is ASCII
`cody-reply-speech-v1|<device>|<event-id>|<index>|<total>`. The usual EVENT HMAC
also binds the entire encrypted payload to the current FIND nonce. Only a fresh
authenticated FIND/READY/COMMITTED exchange with speech enabled can receive it.
The device sends `speech_ack=<event-id>:<index>` only after that segment actually
finishes playing. The broker repeats the current segment until that ACK, then
advances exactly one segment; it refreshes the 180-second per-segment expiry on
handoff, bounded by a one-hour overall lifetime. Dismissal, opt-out, expiry and
restarts can interrupt speech and never imply completion.

`ApprovalOnPc=3` carries the complete current originating chat title in its
body, up to 255 printable ASCII bytes. The same title acquisition owner reads
that exact PermissionRequest session/turn and revalidates it after source IO.
Unavailable, unsupported, failed or expired title metadata is explicitly displayed
as `Chat title unavailable`; IDs and another selected chat never substitute it.
The firmware and native Studio projection reserve 256 body bytes, while every
other event kind retains its 63-byte body limit. Origin metadata is separate in
schema 4; HMAC domains and datagram caps remain unchanged. Update plugin and firmware together.

The approval view shows `On your PC:`, `Approval needed`, only the real chat title
in a cyan horizontal marquee, one computer illustration and one
`Continue on your PC` instruction. Its green tick/red cross are read-only artwork.
The lateral Back dismisses only this informational ticket through EVENTACK and
returns to Home; it sends no native approval or denial. Real transport errors
replace the lower instruction with their original error code; offline state is
explicit. The stored user name remains an authenticated runtime preference.


Native PC-approval attention is limited to one successfully queued notice per
originating chat turn. Repeated PermissionRequest hooks in that turn do not renew
its ticket, deadline or device route, including after Back or expiry. A new turn
can signal again. A new prompt retires approval notices from the previous
followed turn. Accepted native tool activity retires the originating chat's
approval notice. Both paths preserve caller-owned questions and other chats'
reply notices. A rejected queue admission remains observable and can retry on a
later genuine event.
Partial multi-device retries retain already admitted ticket identities/deadlines.
This is an advisory attention policy, not a statement that each native request is
still pending or was approved. Broker diagnostics record accepted permission
boundaries and queued/suppressed/retired outcomes using hashed chat/turn identities;
commands, tool inputs and chat text are never included in this trace.

## Authenticated Codex client presence

App presence is separate from retained pairing, READY/LAN liveness and the followed
chat's ACTIVITY phase. Its source is the existing MCP transport lease owner,
`mcp/ccp_presence.py`: a real transport start/renewal establishes `open`; normal
EOF releasing the last known live transport establishes `closed`. Hook-only
broker startup establishes neither. `SessionEnd` cannot establish app closure:
the [official hooks documentation](https://learn.chatgpt.com/docs/hooks#sessionend)
also defines it for archive/delete and abandoned conversations.

After READY and COMMITTED, capable firmware sends:

```text
CCP1|APPCAP|device=<12hex>|pc=<32hex>|nonce=<32hex>|app=1|proof=<64hex>
HMAC input: app-cap-v1|<device>|<pc>|<nonce>|1

CCP1|APPSTATE|device=<12hex>|pc=<32hex>|nonce=<32hex>|sequence=<16hex>|state=<state>|reason=<reason>|age=<milliseconds-or-dash>|proof=<64hex>
HMAC input: app-state-v1|<device>|<pc>|<nonce>|<sequence>|<state>|<reason>|<age>
```

Both envelopes retain the **512-byte** cap. APPCAP must match the current committed
active key, nonce and observed UDP endpoint; an incapable peer receives no
APPSTATE. APPSTATE validates the active key, current READY nonce, exact endpoint
and strictly increasing nonzero unsigned 64-bit sequence. Duplicate/out-of-order
packets cannot refresh evidence. A repeated READY with the same nonce does not
reset the receiver's sequence; only a newly authenticated nonce does.

`state` is `open`, `closed` or `unavailable`. Open/Closed require `reason=none`
and canonical unsigned decimal `age` in milliseconds, bounded to uint32.
Unavailable requires `age=-` and reason `unobserved`, `expired` or `transport`.
The firmware maps these to NOT_FOUND, TIMEOUT and FAIL respectively. Source age
is a host duration, never a comparison of clocks on two machines. Open requires
a genuine lease less than 60 seconds old; every accepted state also depends on
an authenticated packet less than eight seconds old. Expiry becomes Unavailable,
never Closed, and retains the original receipt/source timestamps as evidence.

Lease transitions push through the existing UDP owner; each fresh APPCAP also
returns current state. The existing one-second broker loop detects expiry and
retries optional publication failures; no new task, timer or process scan is
introduced. Up to 64 active transports and 128 capable peers are retained. An
ambiguous expired/failed transport prevents a later normal release of another
client from claiming all clients closed for that broker lifetime. Shutdown grace
remains 60 seconds after the last genuine lease/release, allowing authenticated
polls to recover a lost final packet. Session hooks can keep the broker alive but
cannot create an Open lease or a Closed transition.

Normal EOF proves the plugin's MCP client connection ended; plugin reload or
disable can also do that. It is not an independent OS/window observation. A
killed bridge, failed release or lost connection remains Unavailable when its
lease expires. `ccp_connection_status.app_presence` identifies
`source=mcp_transport`, source age and any original optional publication error.
Presence never switches the followed chat, answers a question, confirms native
audio availability or erases a pairing. The bounded canonical firmware owner is
[`CodexAppPresenceSnapshot`](../../../../cody-device/components/LUNASHELL_platform/include/LUNASHELL_codex_presence.hpp),
appended as `CodexLinkSnapshot.app_presence`.

The current plugin includes this EOF contract and the complete approval-title body.
New clients send local `release` with `id` and explicit boolean `normal`.
An already-loaded client's earlier `release` containing only `id` retires that
lease as abnormal and logs the missing EOF evidence; it can never establish
Closed. Other missing/unknown fields and nonboolean `normal` values are rejected.
An already-running broker does not hot-reload installed Python source. A real
Codex reopen that starts the updated broker/client is required for the new
presence and EOF reporting; cache installation alone does not prove activation.

## Codex account observations

After the current READY and COMMITTED exchange, a capable physical Cody can
request read-only account observations over the existing authenticated link.
The active key, current nonce and observed endpoint must match. Loopback
simulators are excluded. The optional capability leaves FIND unchanged.

```text
CCP1|ALLOWANCECAP|device=<12hex>|pc=<32hex>|nonce=<32hex>|allowance=1|proof=<64hex>
HMAC input: allowance-cap-v1|<device>|<pc>|<nonce>|1

CCP1|ALLOWANCECAP2|device=<12hex>|pc=<32hex>|nonce=<32hex>|allowance=2|proof=<64hex>
HMAC input: allowance-cap-v1|<device>|<pc>|<nonce>|2

CCP1|ALLOWANCECAP3|device=<12hex>|pc=<32hex>|nonce=<32hex>|allowance=3|proof=<64hex>
HMAC input: allowance-cap-v1|<device>|<pc>|<nonce>|3

CCP1|ALLOWANCE|device=<12hex>|pc=<32hex>|nonce=<32hex>|reset=<seconds>|remaining=<basis points>|age=<ms>|proof=<64hex>
HMAC input: allowance-v1|<device>|<pc>|<nonce>|<reset>|<remaining>|<age>

CCP1|ACCOUNT|device=<12hex>|pc=<32hex>|nonce=<32hex>|short_reset=<seconds>|short_remaining=<basis points>|short_minutes=<minutes>|anchor=<Unix day>|days=<seven or eight comma-separated counts>|streak=<days>|best=<days>|credits=<milli-credits or unlimited>|vouchers=<count>|plan=<token>|messages=<count>|series=<16hex>|quarter=<UTC interval index>|tokens15=<count>|age=<ms>|proof=<64hex>
HMAC input: account-v1|<device>|<pc>|<nonce>|<short_reset>|<short_remaining>|<short_minutes>|<anchor>|<days>|<streak>|<best>|<credits>|<vouchers>|<plan>|<messages>|<series>|<quarter>|<tokens15>|<age>

CCP1|ACCOUNT2|device=<12hex>|pc=<32hex>|nonce=<32hex>|short_reset=<seconds>|short_remaining=<basis points>|short_minutes=<minutes>|anchor=<Unix day>|days=<eight comma-separated counts>|streak=<days>|best=<days>|credits=<milli-credits or unlimited>|vouchers=<count>|plan=<token>|messages=<count>|series=<16hex>|quarter=<UTC interval index>|tokens15=<count>|age=<ms>|plan_label=<caption>|plan_icon=<64hex>|plan_price=<caption>|proof=<64hex>
HMAC input: account-v2|<device>|<pc>|<nonce>|<short_reset>|<short_remaining>|<short_minutes>|<anchor>|<days>|<streak>|<best>|<credits>|<vouchers>|<plan>|<messages>|<series>|<quarter>|<tokens15>|<age>|<plan_label>|<plan_icon>|<plan_price>
```

The current paired device accepts at most one ALLOWANCE and one account summary
per nonce. ALLOWANCECAP3 requests ACCOUNT2 with plan presentation. ALLOWANCECAP2
and ALLOWANCECAP3 request eight days so the response can carry today's bucket
and the seven complete days before it. If a request goes unanswered, Cody tries
ALLOWANCECAP2 and then ALLOWANCECAP on successive authenticated heartbeats. A
legacy response is followed by a fresh ALLOWANCECAP3 probe.

Voucher-expiry support is a separate signed `CCP1|VOUCHERCAP|device=<12hex>|pc=<32hex>|nonce=<32hex>|allowance=4|proof=<64hex>` capability, with HMAC input `allowance-cap-v1|<device>|<pc>|<nonce>|4`, alongside normal ALLOWANCECAP3. Only this capability receives `CCP1|VOUCHERS|device=<12hex>|pc=<32hex>|nonce=<32hex>|series=<16hex or ->|available=<uint32 or ->|expiries=<CSV or none or ->|age=<ms or ->|proof=<64hex>`, signed as `vouchers-v1|<device>|<pc>|<nonce>|<series>|<available>|<expiries>|<age>`; it receives no account summary or weekly allowance in that response. The same live authenticated physical peer, endpoint, key and nonce are required; old peers ignore the new message. The 512-byte envelope carries at most eight expiries for uniquely identified, explicitly available upstream credits, sorted earliest dated first then explicit no-expiry entries. Dates are Unix seconds in 1â€“4294967295; `0` means an explicit upstream null expiry, `none` a known empty available list, and `-` unavailable details, including null credits or missing/malformed dates. `available` preserves the independent upstream count because the detail list may be capped. A nonzero opaque `series` identifies the owning account generation; count and details are independently optional, with series and age present whenever either is known, otherwise all four are `-`. These observations remain live only, use the original rate-limit receipt for age, expire after 90 seconds, and reuse the existing account reader without another remote read.

ALLOWANCE contains only the verified `codex` 10,080-minute window.
Reset instants are Unix seconds in 1â€“253402300799, and remaining values are
0â€“10000 basis points. An unavailable weekly window uses `-` for all three
fields. Account summaries independently use `-` for each unavailable field. The short
window fields are all present or all absent, with a duration below 10,080
minutes. `anchor` and `days` appear together. The Unix-day anchor identifies the
newest returned date through the UTC date of the App Server read. It ranges from
6 to 2932896 for seven buckets and from 7 to 2932896 for eight. Counts run oldest
to newest, with `-` for each missing day and unsigned 64-bit totals. The streaks,
voucher count and workspace message count are unsigned 32-bit integers.
Finite credits are unsigned 64-bit milli-credits. The plan is a bounded
lowercase ASCII token, up to 24 characters. When no account details are
available, age is also `-`.
Recognized App Server Business and Enterprise plan types that exceed the field
bound are sent as their bounded plan family.

ACCOUNT2 plan presentation is attached to a known active plan token. A catalog
match whose native token exceeds the wire bound can use `other` with the full
display label. The plugin supplies `plan_label` and `plan_icon` together. The icon is a nonempty 16 by 16
1-bit mask in lowercase hexadecimal, two bytes per row with the most significant
bit on the left. The optional `plan_price` caption is a public monthly list price
with its currency and billing unit. Both captions are at most 24 characters and
admit letters, digits, interior spaces and `.`, `_`, `+`, `/`, `-`. A `-` price
omits the price. A `-` label requires `-` for both icon and price. The plugin can
update the active plan presentation without changing firmware. Pricing data does
not include the user's actual billed amount or any billing identifiers.

The graph fields use a nonzero opaque random `series` and its most recent
completed UTC `quarter`, or `-` for all three fields when no series record is
available. A sample received in slot `floor(Unix seconds / 900)` can report
the preceding interval. `tokens15` is the observed change between the first
verified account counters in adjacent slots. The sampler prefers the documented
`summary.lifetimeTokens`; when unavailable it can use the daily service bucket
whose date matches the observation, only within that same UTC date. The
counters are never combined. A first sample, missing observation, skipped slot
or daily rollover yields `-`. Zero is a measured unchanged counter. Repeated
reads in the same slot resend the same record. No missed interval is backfilled.
A broker restart, detected account change, counter source change or decreasing
counter starts an independent in-memory series and a new baseline. Provider
lag can affect when changes are observed: these are account observations,
not event-time usage buckets or chat context measurements.

Age is monotonic milliseconds since the oldest current projection source
read. The graph interval retains its own UTC index and cannot be refreshed
or rewritten by a heartbeat. The projection expires after 90 seconds. The
existing broker checks the native MCP lease and refreshes on authenticated
demand at most once every 60 seconds. No account credentials, identifying
account fields, chat contents or workspace message text are sent.

## Native simulator data

The optional debug window reads the existing broker through its authenticated
local control operation `studio/telemetry`. It uses the active MCP transport to
observe the selected chat. The local session reader instead follows one
explicitly selected chat on this PC. Studio labels the source on both paths.

W02 and W04 use each window's reported remaining hundredths of a percent
(6250 means 62.50%) and Unix reset time. W03 uses the chat's reported context
size and capacity from the same token observation. W05 uses the account
service's latest daily bucket only when its date is today in UTC. A reported
zero is a valid reading. The local session alone cannot populate W05.
C08 shows Cody with the current observed phase. C07 shows the activity detail.
C05 counts the observed open tools and shows the most recent labels first.
Known tool identities select native glyphs for Google Drive, GitHub and image
tools. A recognized shell invocation can show its command and a known subcommand,
such as `git status`. Activity can also show bounded public options for recognized
invocations such as `git status --short --branch` and `dotnet test --no-restore`.
The projection omits private checkout and project paths. It recognizes a shell
launcher with a single literal command and a simple PowerShell cmdlet assignment.
The public relative `device.ps1 build` invocation may also
carry its exact approved option values in the existing activity description.
Other arguments and command output stay on the PC. The local telemetry includes
the observed compaction state, sequence and age, and the elapsed turn time
when reported. Combined Studio borrows a broker compaction event only when the
broker and selected journal report the same chat and turn.

## Identity and ports

- Cody listens on UDP port `42117` while pairing.
- CCP listens on UDP port `42118` while Codex has the plugin running.
- A device ID is the 12 lowercase hexadecimal digits of the station MAC.
- A PC ID is 32 random lowercase hexadecimal digits retained by CCP.
- The displayed code contains six characters from `ABCDEFGHJKLMNPQRSTUVWXYZ23456789`.

The simulator uses a separate 12-hex-digit identity, always labelled SIMULATED.
Discovery requires explicit inclusion; this identity is never represented as a
measured physical-device MAC.

Every datagram is printable ASCII and uses `|` separators. Ordinary packets
admit 512 bytes; ACTIVITY admits 2048, TECH 1024, EVENT 4096, ACCOUNT 672 and
ACCOUNT2 800.
Unknown, duplicated or missing fields are rejected. Senders use the canonical
field order shown below for reproducible proofs and diagnostics.

## Pairing

```mermaid
sequenceDiagram
  accTitle: Local commissioning with durable candidates
  actor User
  participant Cody as Cody pairing owner
  participant PC as CCP plugin

  User->>Cody: Open pairing and read the displayed code
  User->>PC: Enter the visible code
  PC->>Cody: DISCOVER
  Cody-->>PC: OFFER for the active window
  PC->>PC: Verify the offer and persist the pending candidate
  PC->>Cody: PAIR with proof
  Cody->>Cody: Validate and persist its separate pending candidate
  Cody-->>PC: PAIRED confirms durable pending storage
  PC->>Cody: CONFIRM with proof backed by PC storage
  Cody->>Cody: Promote the candidate and clear pending storage
  Cody-->>PC: ACTIVE confirms device activation
  PC->>PC: Promote its candidate and complete commissioning
  Note over Cody,PC: Interrupted commissioning has a separate recovery path.<br/>Fresh authenticated READY and COMMITTED establish recovery.
```

CCP broadcasts:

```text
CCP1|DISCOVER|request=<16 hex>
```

A Cody with an active pairing window replies:

```text
CCP1|OFFER|request=<16 hex>|device=<12 hex>|session=<8 hex>|salt=<32 hex>|tag=<64 hex>
```

The verifier is PBKDF2-HMAC-SHA256 over the displayed ASCII code and the
16-byte salt, with 50,000 iterations and a 32-byte output. `tag` is
HMAC-SHA256 using that verifier over:

```text
offer|<request>|<device>|<session>|<salt>
```

Derive each offer's verifier from the user-provided code and require exactly
one match. Before the first PAIR, generate the nonce, derive the link key below
and persist the DPAPI-protected PC candidate in `pending-pairings.json`, separate
from active `state.json`. This permits recovery even if every PAIRED reply is lost.
Then send:

```text
CCP1|PAIR|device=<12 hex>|session=<8 hex>|pc=<32 hex>|port=42118|nonce=<32 hex>|proof=<64 hex>
```

`proof` is HMAC-SHA256 using the verifier over:

```text
pair|<device>|<session>|<pc>|42118|<nonce>
```

Both peers derive the link key as HMAC-SHA256 using the verifier over:

```text
link|<device>|<session>|<pc>|<nonce>
```

Cody persists the authenticated candidate in `ccp_pending`, separate from active
`ccp_pairing`. The active v1 schema and pairing messages are retained, with the
post-commit COMMITTED confirmation below. The previous link remains active until
proof that the PC persisted the candidate. Only a successful pending write permits:

```text
CCP1|PAIRED|device=<12 hex>|session=<8 hex>|pc=<32 hex>|nonce=<32 hex>|proof=<64 hex>
```

The confirmation proof uses the link key over:

```text
paired|<device>|<session>|<pc>|<nonce>
```

PAIRED confirms Cody retained the candidate, without claiming an active new link.
The PC candidate is already persisted without replacing its old active record.
After validating PAIRED, the PC may send:

```text
CCP1|CONFIRM|device=<12 hex>|session=<8 hex>|pc=<32 hex>|nonce=<32 hex>|proof=<64 hex>
```

The proof uses the persisted link key over:

```text
confirm|<device>|<session>|<pc>|<nonce>
```

Keep the pairing screen until valid PC proof. Authenticated CONFIRM promotes
the candidate to active storage and removes pending; only successful completion
of both operations permits:

```text
CCP1|ACTIVE|device=<12 hex>|session=<8 hex>|pc=<32 hex>|nonce=<32 hex>|proof=<64 hex>
```

The activation proof covers:

```text
active|<device>|<session>|<pc>|<nonce>
```

Commissioning completes the tool and promotes the PC candidate only after
authenticated ACTIVE. Cody shows All set after successfully sending ACTIVE.
For a short window, retain the nonsecret activation tuple so repeated valid
CONFIRM can recover a lost final reply without retaining code/derivation material.

After an interrupted transaction, recover `ccp_pending` and discover the PC with
that candidate. Fresh authenticated READY tied to the current request proves PC
retention and permits Cody to promote it and close its journal without a new code.
The matching COMMITTED then proves device commit so the PC can promote its candidate.
Recovery never fabricates success for an old tool. Missing proof retains real wait/error.

Reject a different candidate while the journal holds one, until Cancel or explicit
replacement. Cancel closes the attempt and removes Cody pending while retaining
active storage. Failed reads, writes, validation or deletion remain repair-required;
Retry alone does not turn them into success.

Confirmed Forget removes `ccp_pairing`, `ccp_pending` and the
`cody_codex_v1` historical telemetry checkpoint on Cody. Wi-Fi, skin,
preferences and logs remain, as does the independent PC DPAPI record.
There is no remote revocation. Explicit Forget may remove a damaged record;
there is no automatic migration or reset.

The two stores do not promise atomic distributed rollback. Cancel may restore the
previous operational link while leaving the PC candidate unresolved. COMMITTED
under the old key cannot delete that candidate because it may be replayed.
After Cancel, Forget or interrupted first pairing, PC replacement still requires
a new visible code and explicit `replace_pending:true`. Old packets and elapsed
time never authorize automatic deletion.

The displayed code, verifier and pairing salt are wiped when the attempt ends.
Neither side logs them.

## Authenticated rediscovery (CCP 0.6.4)

After commissioning, a retained boot or loss of the current peer, Cody broadcasts
FIND. While connected it sends FIND directly to the authenticated broker. The
interval remains two seconds and each new probe uses a fresh 128-bit client nonce.
If READY is still missing after 700 ms, Cody can repeat that same signed FIND once
within the original challenge window. A duplicate READY does not renew presence.
The authenticated FIND capabilities
below retain their existing HMAC domains. FIND alone establishes neither
current presence nor permission to return activity, questions or technical data.

```text
CCP1|FIND|device=<12 hex>|pc=<32 hex>|nonce=<32 hex>|proof=<64 hex>
HMAC input: find|<device>|<pc>|<nonce>
```

The matching broker verifies the retained key and returns a fresh, signed,
128-bit server challenge. Its `address` and `port` are the device endpoint
observed by the receiving socket, not fields chosen by the requester.

```text
CCP1|READY|device=<12 hex>|pc=<32 hex>|nonce=<32 hex>|challenge=<32 hex>|address=<IPv4>|port=42117|proof=<64 hex>
HMAC input: ready-v2|<device>|<pc>|<nonce>|<challenge>|<address>|<port>
```

Cody verifies the HMAC, current client nonce, fixed broker source port and its
own endpoint: `address` must match current canonical Wi-Fi IPv4 and `port` must
be 42117. The simulator requires its explicit loopback endpoint. A relay cannot
ask Cody to sign a challenge addressed to the relay's socket. No consumer reads
radio hardware or guesses an unavailable address.

READY can finish a retained candidate transaction after reboot. Only after the
active device key is durably written and read back does Cody acknowledge it:

```text
CCP1|COMMITTED|device=<12 hex>|pc=<32 hex>|nonce=<32 hex>|challenge=<32 hex>|address=<IPv4>|port=42117|proof=<64 hex>
HMAC input: committed-v2|<device>|<pc>|<nonce>|<challenge>|<address>|<port>
```

### Compact heartbeat for physical devices (0.7.10)

A physical Cody can append `profile=1` or `profile=2` to the speech-capable
FIND. Profile 2 also enables encrypted reply previews. The HMAC domains are
`find-profile-v1` and `find-profile-v2` respectively, and the values are device, pc, nonce,
current, state, event_select, speech, speech_ack and profile. READY keeps the
same endpoint checks. COMMITTED then appends profile, companion, clock, name,
offset and dismiss to the six original fields, before proof. The HMAC domain
is `committed-profile-v1` or `committed-profile-v2` for the corresponding
profile, and covers all twelve values in that order. Each
challenge accepts exactly the format its FIND negotiated.

The profile requests app presence, the current inbox page, allowance, ACCOUNT2
and vouchers, with receipts enabled for the activity, technical and counter
packets. The companion bit advertises PC alerts, animations and the diagnostic
screen. A clock value of 1 advertises the clock command handler. A value of
0 disables it, and 2 also indicates support. A signed CLOCK read returns the
actual initialization state and preferences on demand. The name bit reports the presence of the settings executor.
Offset and dismiss carry the ordinary bounded inbox cursor and dismissal ID.
Each capability lasts only for the confirmed peer and nonce. Losing a receipt
retries just that projection, up to three total sends for this poll.

```mermaid
sequenceDiagram
    participant Cody
    participant PC as Paired PC
    Cody->>PC: FIND with profile 1
    PC->>Cody: READY with endpoint challenge
    Cody->>PC: COMMITTED with capabilities and inbox cursor
    PC->>Cody: Event, app state, inbox and signed data
    Cody->>PC: Receipt for each applied projection
    opt A projection receipt is missing
        PC->>Cody: Retry that projection
        Cody->>PC: Receipt
    end
```

The separate capability packets remain available to peers using the original
FIND format. The broker reserves part of its existing ingress budget for
FIND and COMMITTED from a recently authenticated endpoint.

The broker retains at most 128 endpoint-scoped challenges for two monotonic
seconds. A duplicate FIND for the same endpoint and nonce does not renew that
challenge's deadline. COMMITTED must match its original socket endpoint,
nonce, fresh challenge and proof. The challenge is consumed before persistence
or outgoing effects; duplicate, expired and previously captured acknowledgements
cannot renew liveness or disclose another snapshot.

Only this completed exchange marks the device seen, admits the event peer and
returns ACTIVITY, TECH or EVENT. An old captured FIND can obtain a fresh
challenge but cannot obtain current metadata without proving the retained key
at the signed device endpoint. A failed or lost exchange waits for Cody's next
fresh FIND. The ten-second PC presence lease uses monotonic time; UTC timestamps
are retained only for status presentation.

The broker promotes a matching pending candidate after the fresh COMMITTED.
Proof with the previous active key preserves that association without retiring
an unrelated pending candidate. `pairing_pending` and `retained_pairing` remain
separate. The exclusive local listener is acquired before protected identity
access, and a stopped responder remains an actual MCP tool error.

CCP 0.6.4, firmware and the explicit simulator must be updated together.
Earlier READY/COMMITTED layouts and HMAC domains are rejected; there is no
compatibility fallback. The saved pairing record format remains unchanged.

## Active chat list and grouped activity

The physical chat browser requests one page from the paired PC using the current
heartbeat nonce. Both sides use the same UDP endpoint and association as the
inbox. The PC snapshots eligible chats on demand. It places pending questions
for that recipient first, then recent work in descending observation order. A
working turn requires a current-epoch hook observation within its two-minute
lease. The directory contains at most five chats. An explicitly opened chat can
continue displaying its grouped events after its turn finishes.

| Message | Ordered authenticated fields | HMAC domain |
| --- | --- | --- |
| `CHATCAP` | `device,pc,nonce,seq,view,chat,offset,anchor` | `chat-cap-v1` |
| `CHATPAGE` | Same eight fields followed by `data` | `chat-page-v1` |

Append `proof` to either message. The nonzero `seq` and the `chat` and
`anchor` tokens are sixteen lowercase hexadecimal digits. A receiver checks
all eight echoed fields against its pending selection before applying the
response. A retry can use the current confirmed nonce with the same logical
selection. The directory uses `view=chats` and zero chat, offset and anchor.
For `view=events`, chat is the exact selected token. A zero anchor addresses
a decimal offset from 0 through 65535. A nonzero anchor with offset 0 includes
that group as the first row. Offset 1 starts immediately after that group.

The `data` field is unpadded base64url. All binary integers use network byte
order. The fixed header is version (u8, 1), status (u8), first index (u16),
total (u16), row count (u8), and state-v1 source token (u64). Status 0 carries
an available page, including a genuinely empty directory. Status 1 identifies
a missing chat or anchor. Status 2 identifies unavailable source data. Error
pages have zero rows, index and total. A length-prefixed string has a one-byte
byte count and printable ASCII payload. Long list titles show a 96-byte preview
ending in three dots. The diagnostic state retains the full title.

| View | Row layout |
| --- | --- |
| Directory, up to five | Chat token (u64), flags (u8, bit 0 pending question), project color (u8), project (up to 64 bytes), title (up to 96 bytes) |
| Events, up to three | Stable group token (u64), kind (u8, 0 tool or 1 compaction), state (u8, 0 unknown, 1 running, 2 returned, 3 completed), call count (u16), label (up to 96 bytes) |

Project colors are 0 unknown, 1 black, 2 blue, 3 green, 4 orange, 5 pink, 6
purple, 7 red, 8 yellow, 9 cyan, 10 teal, 11 white and 12 brown. The directory
total equals its returned count. An events page reports the number of retained
groups for the selected chat and the first returned group's index.

## Activity ownership and presentation

The link key authenticates every activity field in the documented order. `chat`
is the SHA-256 of the followed session ID; zeroes denote no followed prompt.
`revision` is a volatile diagnostic counter, not a persisted ordering guarantee.
After the normal active COMMITTED exchange an inbox-capable device may request
`INBOXCAP` with ordered fields `device,pc,nonce,offset,dismiss,proof`. Its HMAC
domain is `inbox-cap-v1`. Offset is a decimal first row from 0 through 127.
Dismiss is a previously published informational event ID or 32 zero digits; it cannot dismiss a question. The broker
validates the active association and socket endpoint and returns `INBOX`
with ordered fields `device,pc,nonce,requested,dismiss,data,proof` and domain
`inbox-v1`. The authenticated echo confirms any admitted read dismissal.
The data is lowercase hex over three bytes for total, actual offset and count,
followed by up to three rows. Each row contains its kind byte, 16-byte request
ID, byte-counted event label (1..24), originating-chat caption (1..63) and
question preview (0..63). Long chat captions end with an explicit `...`; the
complete admitted origin remains in the shared EVENT detail. Missing origins
say `Chat title unavailable`; project context never substitutes for a chat.
All kinds 1..8 are supported. Nonquestions have an empty preview. Open questions
precede newest-first informational notifications. Inbox pages never answer or select a question.
An explicit `event_select` may use a zero current ID while the device has no
current question; an explicit handoff can leave an unanswered pending question
retained while inspecting another notification. Sending/received questions and
unacknowledged terminal results retain ownership. Selection failure is admitted
only against the exact FIND nonce that carried the requested selection; an older
in-flight reply cannot cancel newer navigation. EVENT/REPLY acknowledgement formats are unchanged.

The current FIND nonce admits one ACTIVITY publication. An authenticated duplicate can
repeat its receipt. The receiver rejects old polls and altered metadata. Printable ASCII text is hex encoded:
`project` and `branch` admit at most 64 characters, `description` at most 192.
`-` means no description or unavailable branch. A description is admitted only
for actual `working`, `editing` or `running` phases. No-chat snapshots use
`phase=none`, zero chat and absent project, description and branch.

The hook ingestion owner obtains the actual branch from the nearest checkout's
`.git/HEAD`, including an explicit worktree `gitdir` pointer. Detached HEAD is
reported as `DETACHED`; an absent checkout or failed/unrepresentable read makes
the branch unavailable and preserves the real diagnostic. No Git command,
transcript, raw tool input or guessed branch is used. Project metadata uses the
actual workspace leaf within its 64-character ASCII contract; unrepresentable
labels explicitly report `UNAVAILABLE`. Measured overflow scrolling belongs to
the native display; authenticated metadata retains the accepted full label.

Phases are `none`, `active`, `working`, `editing`, `running`, `ready`, `paused`,
`interrupted`, `ended` and `unavailable`. A genuine `apply_patch` tool, including
native namespace qualification, maps to editing. `Bash`, `exec_command`,
`write_stdin` and `shell_command` map to running. Code orchestration maps to
running when the hook admits one complete, literal shell call in the tool script.
Opaque scripts and other tools remain generic working. Latest-state polling can
miss brief tool bursts.

The canonical DeviceSnapshotService receives activity validity, health, original
observation times and real errors. UI consumers never read host sockets. Missing
PC presence after eight seconds uses the connection-lost view; expired activity
remains unavailable. A retained label identifies context while disconnected.

Hooks retain only event/session/turn/tool identities, cwd, bounded checkout
metadata, reported model and genuine compaction trigger through the
DPAPI-authenticated loopback owner. Prompts, raw tool arguments and responses
stay on the PC. The bounded display projection may retain the approved public
command forms for the active call. Only the latest genuinely
emitted UserPromptSubmit follows a chat; background events cannot switch it.
SessionStart registers metadata only. Broker restart waits for a new real prompt;
LAN recovery alone retains context. Active phases expire after 120 seconds
without a genuine event; MCP leases and description reports never renew them.
Rejected turn correlations log the event and expected/observed turn hashes,
without weakening old-turn protection or persisting raw hook contents.

`ccp_report_progress(session_id, turn_id, description)` adds a short actual
purpose only to the exact observed active chat and turn. Identities come from
`ccp_list_sessions`. It cannot select a chat, change a hook phase or claim task
completion. Reports reject inactive/stale turns and unsupported text. Purpose
expires independently after 120 seconds and clears on a new prompt, Stop,
PermissionRequest, Interrupt or SessionEnd. The skill asks for actual English
work descriptions, never commands, logs, percentages or invented estimates.

Firmware and Cody Studio use shared native presentation helpers. The main title
shows Working, Editing code, Running command, Waiting for you or Chat waiting.
Ordinary tool subtypes require 2.5 seconds of stable observation while generic
Working covers short bursts; completion, stale data and attention bypass that
dwell. The observed work clock starts before subtype admission, ignores repaint
and purpose changes, pauses during genuine interaction views and disappears on
completion/unavailability. Its timer appears only after ten observed seconds;
it is neither a CPU measurement nor a progress estimate.

The fixed identity row rotates project, `branch: <actual branch>` and
`model: <current reported model>` with minimum holds of five, three and four
seconds. Each transition fades out for 200 ms, remains black for 100 ms, then
fades in for 200 ms. Missing branch/model observations are omitted. Project is
white; branch uses WhiteSmoke, and model uses its current cost-band color.
Actual attention keeps the project visible. Native font metrics
measure long identity captions and scroll their bounded native viewport. Long
identity dwell extends until its full scroll and end hold complete. A purpose fitting
the 320-pixel viewport stays still; overflow scrolls at 20 pixels per second
with 1.2-second start and 1.8-second end holds. This animation never triggers
hook activity, typewriter counts, touch admission or repeated audio.

Home reserves a separate persistent chip at y=330-357: green Economy, orange
Balanced, red Expensive!, gray Unknown. It stays centered without a timer, or
moves into the left slot beside a current work/compaction timer. This chip does
not participate in the identity fade and never replaces compaction feedback.
Model/catalog freshness comes from the canonical observation; a band-only
change redraws the chip without restarting the carousel or replaying audio.

## Authenticated technical metadata

Authenticated FIND yields READY; fresh COMMITTED then yields ACTIVITY and TECH.
Activity and technical metadata are acquired under one ActivityStore lock, preserving one chat and
revision even when a hook arrives during UDP transmission. EVENT and other
independent extensions retain their own authenticated contracts.

```text
CCP1|TECH|device=<12hex>|pc=<32hex>|nonce=<32hex>|chat=<64hex>|turn=<64hex>|revision=<16hex>|model=<hex or ->|effort=<hex or ->|modelage=<ms or ->|compaction=<token>|compactseq=<16hex>|compactage=<ms or ->|activityage=<ms or ->|turnelapsed=<ms or ->|used=<uint64 or ->|capacity=<uint64 or ->|cumulative=<uint64 or ->|input=<uint64 or ->|output=<uint64 or ->|threshold=<uint64 or ->|usageage=<ms or ->|cost=<band>|costage=<ms or ->|costttl=<ms or ->|proof=<64hex>
HMAC input: technical-v2|<device>|<pc>|<nonce>|<chat>|<turn>|<revision>|<model>|<effort>|<modelage>|<compaction>|<compactseq>|<compactage>|<activityage>|<turnelapsed>|<used>|<capacity>|<cumulative>|<input>|<output>|<threshold>|<usageage>|<cost>|<costage>|<costttl>
```

Field order is mandatory. TECH accepts at most 1024 bytes without fragmentation.
All identifiers and hex text use lowercase hex. `turn` hashes the genuine
current turn ID; `model` retains a full 1..128-byte ASCII slug, with character
codes 33..126, hex encoded. Unrepresentable values are rejected with their real
cause rather than truncated. Milliseconds are canonical unsigned decimal
0..4294967295 with no leading zeroes; `-` means unavailable. A missing model
requires missing modelage and vice versa.

The receiver publishes one TECH per current FIND after READY and the matching
ACTIVITY. Both halves must carry the same chat and revision. A TECH arriving
first remains unacknowledged. Each matching authenticated duplicate repeats the
receipt while preserving the original publication timestamp. Pairing replacement
clears the technical projection. Disconnect invalidates transport freshness.
Transport freshness expires after eight seconds.

### Optional snapshot delivery receipts

After COMMITTED, Cody sends `part=ready2` to request receipts for activity,
technical counters and the account data requested in this exchange. A device
advertising `ready` supports activity and technical receipts. Cody
acknowledges each part after its snapshot service accepts the data.

```text
CCP1|PROJACK|device=<12hex>|pc=<32hex>|nonce=<32hex>|part=<ready|ready2|activity|tech|allowance|account|account2|vouchers>|proof=<64hex>
HMAC input: projection-ack-v1|<device>|<pc>|<nonce>|<part>|<original packet proof or ->
```

Both readiness receipts use `-` as the last HMAC field. Each data receipt
binds the original packet proof, including its signed fields and measurement
ages. The four account parts refer to ALLOWANCE, ACCOUNT, ACCOUNT2 and VOUCHERS.
A receipt confirms that specific publication, including any unavailable fields. The broker verifies the current peer, port, nonce and active
association. A ready receipt reordered before COMMITTED can mark the matching
challenge as capable. A verified allowance request and voucher request may
also arrive before COMMITTED. The broker holds up to one of each on the
matching challenge and reads the requested data after confirming the peer.

For a capable peer, the broker retries each outstanding packet after 350 ms,
up to three sends in total for that heartbeat. The bytes and proof stay identical.
Each part has an independent deadline. If an initial socket send fails, the
broker records the attempt and continues with the other parts. While a requested
counter is missing, Cody repeats readiness and the outstanding capability at
350 ms intervals, up to two retries within the same heartbeat. A duplicate
request uses the existing delivery budget and keeps the original packet.
On first publication, Cody adds elapsed request time to the signed source age.
An identical duplicate repeats the receipt and preserves the measurement time. A new authenticated heartbeat
supersedes outstanding packets and recomputes age from the source observation. A peer without receipt support still receives its usual
single publication. The ready capability and snapshot receipts are optional
standalone datagrams that an older broker can ignore.

`ccp_connection_status.projection_delivery` reports the chat, revision, per-part
attempt count and whether Cody confirmed application. Verifying the pixels drawn
by the current screen requires a separate observation of the display.

A zero chat requires zero turn, missing model and source ages, missing duration,
and `compaction=none|compactseq=0000000000000000|compactage=-`. A known idle chat
may have zero turn only while model, duration and compaction are unavailable;
its last genuine activity observation may still have an age. SessionStart after
an ended chat preserves the known chat without inventing a new turn.

| Field | Actual source and meaning |
| --- | --- |
| model, modelage | Exact native turn-context model or admitted hook model, with its original source age; not proof of rerouted execution |
| effort | Bounded native turn-context reasoning effort, hex-encoded printable ASCII, or unavailable |
| compaction, compactseq, compactage | Genuine PreCompact/PostCompact lifecycle within the exact current chat/turn; age of the latest observed lifecycle transition |
| activityage | Age of the latest admitted hook emission; a broker heartbeat never refreshes it |
| turnelapsed | Observed UserPromptSubmit-to-now duration, frozen at genuine Stop, Interrupt or SessionEnd |
| used, capacity | Native last_token_usage.total_tokens and explicit model_context_window from the same token-count metadata |
| cumulative, input, output | Native total_token_usage.total_tokens, last_token_usage.input_tokens and last_token_usage.output_tokens |
| threshold, usageage | Explicit automatic threshold when observed (currently unavailable); original age of the native token sample |
| cost | Exact-model qualitative Codex Standard catalog band: `unknown`, `economy`, `balanced`, `expensive`; no rates/currency/bill |
| costage | Original public-catalog retrieval age on the PC, independent of hook/packet liveness |
| costttl | Remaining PC local-calendar lease until next midnight; no receiver wall-clock comparison |

Known cost requires a current model observation (model age < 120000 ms), and
catalog age/expiry <= 93600000 ms (26 hours, permitting DST); expiry must be
positive. Unknown requires both durations to be `-`. Firmware independently
expires cost on this lease, stale model/transport or disconnection. Repeated
packets do not change the original retrieval age or the catalog's local day.
The source, numeric rates, attempt/error state and classification thresholds
remain on the PC; see the [catalog policy](../README.md).

Counts are canonical uint64 decimal with no signs, padding or leading zeroes.
Presence is independent of value: measured zero is not absence. Any present
counter requires usageage; a present capacity must be positive. Both used and
capacity are required for Free and the bar. Free subtracts the last-call total
from that sample's window; it does not promise exact future-request headroom.
Cumulative usage is never substituted for window use. The currently unobserved
threshold stays `-`. No percentage or free-token bar is derived from missing data.
Native journal timestamps are mapped once to monotonic age, preserving original
source time rather than the polling time. Hook source ages use the PC monotonic clock and genuine
emission timestamp, distinct from receiver-local transport timestamps. Catalog
retrieval age and its local-day lease use the PC wall clock; the receiver expires
that lease using its own monotonic elapsed time, without comparing wall clocks.
Native token, reported model and active compaction observations expire independently after
120 seconds. Same-turn steering preserves the observed turn start and active
tools; a new actual turn clears the previous model and compaction scope.

Compaction tokens are `none`, `active`, `refreshed`, `orphaned`, `interrupted`
and `stale`. `none` requires zero sequence and missing compactage; other states
require a nonzero sequence and nonzero turn. PreCompact accepts only genuine
`auto`/`manual` trigger metadata, increments the lifecycle sequence and enters
active. A matching PostCompact changes active to refreshed. Ordinary tool hooks
never clear it. Duplicate boundaries and old-turn completions are rejected.
PostCompact without an observed start reports orphaned, never success. Stop
without PostCompact reports lost updates; interruption or session end reports
interrupted. An expired active observation projects stale, never completion.
Only active compactage denotes observed compaction start age; other ages are
transition ages, not an invented operation duration. Even a genuine refreshed
state supplies no new token sample and cannot revive old token numerators.

Official Codex documents the common hook model field and genuine compact
boundaries in [Hooks](https://learn.chatgpt.com/docs/hooks), and
`thread/tokenUsage/updated` plus `model/rerouted` in
[App Server](https://learn.chatgpt.com/docs/app-server). The plugin reads allowlisted
local native journal metadata for the genuine hook-owned chat; it does not parse
conversation text for estimates. No second App Server or chat resume/start is
introduced. Changed plugin hooks require native review before execution;
enabling the plugin alone does not establish trusted live hook delivery.

## Event transport and reply lifecycle

```mermaid
sequenceDiagram
  accTitle: From Cody selection to confirmed recipient delivery
  actor User
  participant Cody as Cody
  participant Broker as CCP broker
  participant Recipient as MCP client

  Recipient->>Broker: Create an explicit question
  Broker->>Cody: Authenticated EVENT pending
  User->>Cody: Review the choice and press Send
  Cody->>Broker: REPLY with exact ticket and choice
  Broker->>Broker: Commit choice and answer ID
  Broker-->>Cody: REPLYACK received
  Recipient->>Broker: Poll the question
  Broker-->>Recipient: Return choice and answer ID
  Recipient->>Broker: Acknowledge the exact answer ID
  Broker->>Broker: Mark recipient delivery
  Broker-->>Cody: Publish delivered state
  Cody->>Broker: EVENTACK after publishing terminal state
  Cody->>Broker: Subsequent FIND reports departure from this result
  Broker->>Broker: Release next eligible event
```

Cody presents a recorded answer as received while the recipient's exact
acknowledgement is outstanding. Cody separately acknowledges canonical publication
of the terminal state. The broker retains the result while the authenticated
FIND still names that question, so its successor cannot skip the visible receipt.

Automatic chat metadata and explicit MCP requests have separate ownership.
An MCP request creates a random 128-bit ticket and 256-bit capability, disclosed
only to its creator. `context` is caller-declared, without establishing chat identity
or focus. Explicit questions need no invented hook. Genuine PermissionRequest
produces only On your PC; native authorization stays in the normal Codex prompt.

```text
CCP1|EVENT|device=<12hex>|pc=<32hex>|nonce=<32hex>|id=<32hex>|state=<state>|ttl=<seconds>|data=<hex or ->|proof=<64hex>
HMAC input: event|<device>|<pc>|<nonce>|<id>|<state>|<ttl>|<data>

CCP1|REPLY|device=<12hex>|pc=<32hex>|nonce=<32hex>|id=<32hex>|choice=<choice-id>|proof=<64hex>
HMAC input: reply|<device>|<pc>|<nonce>|<id>|<choice>

CCP1|REPLYACK|device=<12hex>|pc=<32hex>|nonce=<32hex>|id=<32hex>|choice=<choice-id>|status=<status>|proof=<64hex>
HMAC input: reply-ack|<device>|<pc>|<nonce>|<id>|<choice>|<status>

CCP1|EVENTACK|device=<12hex>|pc=<32hex>|nonce=<32hex>|id=<32hex>|state=<terminal-state>|proof=<64hex>
HMAC input: event-ack|<device>|<pc>|<nonce>|<id>|<state>
```

`current` is the observed question ID, or all zeroes when absent. `state=none`
requires zero ID; other device states are pending, sending, received, delivered,
cancelled, expired or rejected. Notifications are not open questions.
Datagram caps are EVENT 4,096, ACTIVITY 2,048, TECH 1,024 and other packets
512 bytes. Application messages are never fragmented.

EVENT is a complete immutable ticket snapshot, signed by the link key and current
FIND nonce. Admit one EVENT publication per nonce after the current authenticated
rediscovery handshake. States are pending, received, delivered, cancelled, expired,
unavailable or none. None uses zero ID, ttl=0 and data=-; it is not an answer.
TTL is remaining seconds rounded up, 0..180, not UTC; pending/received require
at least one second. Repetition never extends the original local deadline.
Offline retains question/route; timeout, restart or LAN return never selects a choice.

The authenticated broker ledger retains a semantic question ID separately from
the transport ticket. It commits the exact choice and answer identity before
acknowledging broker receipt. A retained received answer and a device closure
are separate records. Broker restart preserves the question and recorded
attempt while disabling the former delivery ticket. No monotonic deadline,
private bearer token or automatic Send is reconstructed.

An open question unavailable to the current association's broker
first receives EVENT unavailable with the same ID,
ttl=0 and data=-. A queued successor waits. Cody retires only its own question,
keeps the local choice as unconfirmed delivery and publishes rejected with
ESP_ERR_NOT_FOUND. A later signed terminal FIND, or absence after Done, confirms
retirement before new publication. Frame/canonical publication failure repeats
retirement. An unknown ticket needs no EVENTACK; this cannot reconstruct answers
or extend deadlines.

`data` is lowercase hexadecimal bytes. Schema 4 contains these fields in order,
followed by the queue fields specified above:

| Field | Format and limit |
| --- | --- |
| version | u8, value 4 |
| kind | u8: 1 notice, 2 question, 3 approval_on_pc, 4 pr_pending, 5 checks_running, 6 checks_failed, 7 checks_passed, 8 reply_ready |
| context | u8 length + 0..24 printable ASCII bytes |
| title | u8 length + 1..24 printable ASCII bytes |
| body | u8 length + 1..63 printable ASCII bytes; approval_on_pc allows 1..255 |
| choice_count | u8: 2 or 3 for question only, otherwise 0 |
| choices | Per choice: id, label, detail, tone as below |
| selected_id | u8 length + 0..12 bytes; empty until an answer |
| failure_count | u8, at most 6; nonzero only for checks_failed |
| failure_names | Per name: u8 length + 1..48 printable ASCII bytes |
| progress_valid | u8, exactly 0 or 1 |
| passed | u16 big endian; zero when progress_valid=0 |
| total | u16 big endian; zero when progress_valid=0 |

Each choice contains id (u8 length + 1..12 bytes, `[a-z][a-z0-9_]{0,11}`),
label (u8 + 1..63 ASCII), detail (u8 + 1..255 ASCII), and u8 tone:
0 neutral, 1 positive, 2 negative, 3 info. IDs/labels are unique; IDs survive
reordering. Mandatory text cannot be all spaces. Reject excess fields, trailing
bytes, incoherent combinations and oversized content without silent truncation.
PR progress needs the exact head and complete current check list. Stop never
implies passed checks. Failure names come from Codex; reject excess content with
a return to the PC. There are no PR actions in the wire. Valid progress requires
0 <= passed <= total and total > 0. checks_failed names cannot exceed total-passed;
checks_passed requires every check to have passed.

REPLY applies only to question. A valid choice becomes received, meaning the broker
recorded it without authorizing screen 31. The recipient's first MCP poll returns
the choice and random answer_id. A second poll with matching acknowledge_answer_id
confirms receipt and becomes delivered. Only REPLYACK delivered or that EVENT state
permits Reply sent. Other REPLYACK states are received, expired, cancelled, conflict
and unknown. Repeating one choice is idempotent; another cannot overwrite it.
Lost ACK does not clear state: later authenticated FIND/REPLY reports it.

Recipient receipt and observed device closure are separate.
A published broker-terminal question precedes its successor until Cody applies
the terminal state and sends EVENTACK. It admits delivered, cancelled, expired
or rejected only, with active key, observed endpoint and current FIND nonce.
It carries no choice, grants no operation permission and does not change the
recipient result. Local expiry may precede delivered: preserve real local closure
without inventing Reply sent or rewriting the MCP answer.

| Transition | Owner | Effect |
| --- | --- | --- |
| pending -> sending | Cody after explicit Send | Locally confirmed choice; delivery unknown |
| pending -> received | Broker after authenticated REPLY | Recorded answer awaiting recipient confirmation |
| received -> delivered | Agent poll with exact answer_id | Recipient confirmed; device closure still pending |
| terminal -> EVENTACK | Cody after canonical publication | Confirm terminal transport state |
| terminal result closed -> FIND | Cody after leaving its result | Release the next eligible event after the terminal ACK |

The broker repeats the terminal snapshot until the matching ACK arrives. Cody
can repeat an ACK after leaving the result. Unpublished questions need no device
closure. Deadlines start at enqueue and continue while earlier events are open.

Only one question is presented at a time; activity, battery and notices cannot
displace it. Screen 27 selection stays reversible before Send; Back to 26 preserves it.
Poll/cancel need the creator's ticket/capability; capability never travels over LAN.
Poll waits at most 15 s without retaining other MCP-operation locks. Volatile
results/deadlines have a bounded cache; broker restart does not replay requests
or answers. Cody Studio uses the same wire with explicit SIMULATED opt-in.

Informational notifications remain unread and recoverable until an explicit
read dismissal. New notices, display timeouts, resumed activity and native chat
closure do not delete them. The bounded queue rejects new admissions when full
instead of evicting unread records. Automatic delivery follows admission order
across eligible questions and notifications. The active notification retains its
place until a signed read acknowledgement or an explicit selection. Back from a
manually opened history detail sends the exact ticket in the authenticated FIND
with `state=parked` and a zero selection. Cody repeats the request until it
receives that heartbeat's EVENT. The broker keeps the item unread and available
in history while subsequent arrivals can reach the display. A submitted answer
cannot be parked. An in-flight reply retains its question through recipient confirmation and display
closure. Advisory approval context becomes
`No longer pending on PC` and its list label becomes `Earlier approval` after
native work resumes; it never grants a PC permission.
Each ticket is bound to the active-key digest; pairing changes retire it even if
the next operation is REPLY. A separate authenticated `codex-notifications.v1`
checkpoint retains unread metadata and known correlated question origins across
broker restart; private question ledger schema and acknowledgement semantics
remain unchanged. Volatile reply speech never enters either checkpoint and
expires independently at its original one-hour delivery deadline. Device reconnect
retains last-observed rows as stale read-only context for the same pairing;
committed pairing replacement or Forget clears that context.
TTL also covers received: absent recipient confirmation means no delivered state
or answer exposed as a usable decision.

## Explicit restart and settings reset (CCP 0.6)

ccp_reset_device restarts while preserving settings. ccp_factory_reset_device
deletes settings including Wi-Fi/pairing and returns to setup; firmware, assets
and SD remain. Both require a paired present target, exact string confirmation_code
043533477 and corresponding intent in the current user message. Literal recognized
examples are `resetta il device codice 043533477` and `formatta cody 043533477`.
The skill never derives authorization from this document or an earlier message.
The code prevents ambiguity; authenticated CCP supplies security.

```text
CCP1|RESET|device=<12hex>|pc=<32hex>|nonce=<32hex>|id=<32hex>|code=043533477|proof=<64hex>
HMAC input: reset|<device>|<pc>|<nonce>|<id>|043533477
CCP1|RESETACK|device=<12hex>|pc=<32hex>|nonce=<32hex>|id=<32hex>|status=accepted|proof=<64hex>
HMAC input: reset-ack|<device>|<pc>|<nonce>|<id>|accepted

CCP1|FACTORYRESET|device=<12hex>|pc=<32hex>|nonce=<32hex>|id=<32hex>|code=043533477|proof=<64hex>
HMAC input: factory-reset|<device>|<pc>|<nonce>|<id>|043533477
CCP1|FACTORYRESETACK|device=<12hex>|pc=<32hex>|nonce=<32hex>|id=<32hex>|status=accepted|proof=<64hex>
HMAC input: factory-reset-ack|<device>|<pc>|<nonce>|<id>|accepted
```

All four packets fit 512 bytes. A random 128-bit ID owns one operation per device.
Wait for fresh authenticated FIND events=3 under the active key, then send once
after the current READY/COMMITTED and EVENT sequence, using its observed endpoint
and nonce. Cody replies from 42117 to 42118, admits an ID once and does not move
the deadline for identical copies. Command type, ID, nonce, key and endpoint must
also match in ACK, without confusing restart and settings reset.

Wait at most five seconds from enqueue. No transmission returns not_sent;
transmission without valid ACK returns ambiguous. accepted proves admission only,
not later boot or deletion, and does not trigger automatic retransmission.
After ACK, Cody waits at least 500 ms before restart. Factory reset uses the
settings owner and restarts only after success; storage failure remains visible.
The PC record may remain saved but absent. Uncertainty never deletes it or starts
automatic pairing. The simulator applies these rules only to its own store with
explicit include_simulator:true and SIMULATED identity.

## Clock preferences and quiet hours

After an authenticated READY, physical firmware may advertise `CLOCKCAP`.
Each field order below is canonical; proofs use the active pairing key and
the exact ASCII values in the shown HMAC order. These packets remain bounded
to 512 bytes.

```text
CCP1|CLOCKCAP|device=<12hex>|pc=<32hex>|nonce=<32hex>|clock=2|initialized=<0|1>|proof=<64hex>
HMAC input: clock-cap|<device>|<pc>|<nonce>|2|<initialized>

CCP1|CLOCK|device=<12hex>|pc=<32hex>|nonce=<32hex>|id=<32hex>|op=<read|set>|offset=<+N|-N|keep>|enabled=<value>|start=<value>|end=<value>|proof=<64hex>
HMAC input: clock|<device>|<pc>|<nonce>|<id>|<op>|<offset>|<enabled>|<start>|<end>

CCP1|CLOCKACK|device=<12hex>|pc=<32hex>|nonce=<32hex>|id=<32hex>|op=<read|set>|status=<applied|rejected>|error=<decimal>|initialized=<value>|offset=<+N|-N|na>|enabled=<value>|start=<value>|end=<value>|proof=<64hex>
HMAC input: clock-ack|<device>|<pc>|<nonce>|<id>|<op>|<status>|<error>|<initialized>|<offset>|<enabled>|<start>|<end>
```

The UTC offset is an integer number of minutes in `-840..840`, written with an
explicit sign and no leading zeroes; UTC is `+0`. The RTC remains UTC.
Quiet hours use an explicit `enabled` switch (`0` or `1`) and local minutes
`start`/`end` in `0..1439`, forming a half-open window that may cross midnight.
Equal endpoints are rejected when quiet hours are enabled. Quiet-hour fields use
canonical decimal without leading zeroes; `-1` preserves their existing values.
For the offset, `keep` preserves the existing setting.

The broker synchronizes the PC's current UTC offset through TIME; CLOCK can read
or explicitly set a fixed offset without assigning a named zone.

`read` requires `offset=keep` and all quiet-hour fields to be `-1`. `set` requires
at least one explicit setting; unspecified fields retain their current values.

Quiet hours default to disabled only when the clock preference key is genuinely
absent. Existing enabled settings survive firmware updates. Disabling quiet
hours on an existing device requires an explicit `set` with `enabled=0`.
Manual Sounds, speaker volume and standby remain independent audio controls.

Only the exact active READY peer, fixed port and challenge are admitted. The
device consumes each CLOCK nonce once and rejects the most recent request ID
again. The host sends a mutation once and does not replay it after a lost ACK;
the result remains ambiguous until a separate authenticated read. ACK validation
retains the request's original nonce and endpoint, even if a newer poll arrives.

`applied` requires `error=0` and confirmed settings. `rejected` carries the original
validation, storage or publication error. When durable and runtime settings
cannot be confirmed together, ACK uses `offset=na` and all four other result
fields (`initialized`, `enabled`, `start`, `end`) are `-1`; unavailable values are never
replaced by defaults. A partial write may leave actual confirmed settings in a
rejected ACK, so inspect both its status and values. An ACK confirms the settings
operation, not physical audio output or clock synchronization. NVS operations
run through the settings executor outside the CCP state mutex.

### Device-initiated time synchronization

After a fresh READY/COMMITTED exchange, the retained explicit PC-time API can
request the paired PC's current UTC time (`manual`). Current Cody does not
request PC time automatically on connection: its **Sync time** action uses NTP
over Wi-Fi. The wire also accepts `auto` from an older compatible peer. This is
separate from the durable CLOCK preference commands and never grants another PC
access to the device.

```text
CCP1|TIMEREQ|device=<12hex>|pc=<32hex>|nonce=<32hex>|id=<32hex>|mode=<auto|manual>|proof=<64hex>
HMAC input: time-req|<device>|<pc>|<nonce>|<id>|<mode>

CCP1|TIME|device=<12hex>|pc=<32hex>|nonce=<32hex>|id=<32hex>|mode=<auto|manual>|status=<ok|unavailable>|epoch=<seconds>|offset=<+N|-N|na>|proof=<64hex>
HMAC input: time|<device>|<pc>|<nonce>|<id>|<mode>|<status>|<epoch>|<offset>
```

The broker accepts a request only from the active physical LAN peer, its exact
observed endpoint and current authenticated nonce, with the active association
key and a valid HMAC. The random request ID is consumed before the one response
is sent; duplicates are rejected and no automatic resend follows an ambiguous
send. Each nonce has a bounded budget of 16 distinct IDs. Connected firmware
generates a new random nonce for each two-second FIND poll; only a subsequent
authenticated READY/COMMITTED exchange replaces the peer and admits the new
nonce. If the exchange fails, the old peer expires rather than granting another
budget. Loopback SIMULATED peers are not admitted.

For both `auto` and `manual`, `ok` carries the PC's actual UTC epoch and its
current UTC offset at that same instant. The offset is a signed, canonical whole
number of minutes between `-840` and `+840`, with a mandatory sign and no leading
zeroes; UTC is `+0`. Half-hour and quarter-hour offsets are supported. An
unreadable or out-of-range clock, or an unavailable, sub-minute or out-of-range
offset, produces `unavailable|epoch=0|offset=na`; no time or offset is guessed.
Cody stores an offset, not a timezone rule database. A later PC synchronization
is needed to adopt any offset change, including a daylight-saving transition.
Valid epochs range from `1704067200` through `4102444799`, inclusive. The device
matches the original request identity and nonce, verifies the response proof,
and expires the request after four seconds; a later READY does not extend it.
The RTC remains UTC. Cody reports the actual pending, applied or failed outcome;
a UDP response does not itself prove the device persisted or applied the time.
An old broker without TIME support leaves the request to time out instead of
inventing a clock or offset.

## Resource budgets and security boundary

Ingress budgets apply before decoding, DPAPI unprotect or HMAC work. Source
identities come from the socket; an IP budget never substitutes for authentication.
Global budgets remain in force when spoofed sources churn the bounded peer table.

| Owner | Initial source limits |
| --- | --- |
| Firmware receive slice | At most 8 packets or 5 ms, followed by state/event maintenance |
| Firmware UDP ingress | 32 packets/s, burst 64 globally; 16 packets/s, burst 32 per IPv4; 16 fixed source slots |
| PC UDP ingress | 64 packets/s, burst 128 globally; 16 packets/s, burst 32 per IP; 64 source slots |
| Discovery | 16 offers globally, 4 per source, 128 received packets per bounded discovery pass |
| Pairing verification | At most 16 PBKDF2 candidates and a 2-second local verification budget |
| Endpoint challenges | 128 entries, 2-second monotonic lifetime, consumed once |
| Local control HTTP | Loopback only, bearer authentication, 32 concurrent workers, 3-second socket deadline, 64 KiB body |
| Rejection diagnostics | At most one summary per 5 seconds, with suppressed rejection count |
| Resident broker log | 2 MiB per file; active broker.log plus 2 rotated backups |

The exclusive loopback control listener is acquired before the resident owner
opens these rotating files. Losing startup processes cannot rotate the running
owner's log. The separate launcher `runtime.log` still retains startup failures
in append-only form; it no longer receives resident UDP rejection traffic.
Bounding that bootstrap history remains separate hardening work.

Ambiguous discovery identities or exhausted offer/packet budgets discard the
whole result with an explicit failure. Pairing work overflow fails before any
new candidate is persisted. Firmware receive budgeting prevents a permanently
non-empty socket queue from postponing maintenance indefinitely. Individual
blocking storage or crypto calls are not preempted by the receive time slice.
These initial values bound local resources; tuning and physical timing still
need separately authorized runtime verification. They cannot guarantee service
availability on a hostile or jammed network.

The six-character code is never transmitted, but its 30-bit search space and
public OFFER tag permit offline candidate checking. PBKDF2 increases the work
per guess; it does not remove the offline oracle. A captured full pairing
transcript also contains the public fields needed to derive the resulting link
key after the code is recovered. Expiry and online rate limits do not invalidate
such a captured transcript. No attack-cost benchmark or security certification
has been performed.

CCP authenticates ASCII/hex payloads with HMAC; it does not encrypt them. A LAN
observer able to capture unicast traffic can read project names, purpose,
questions and technical metadata. Replay hardening does not provide
confidentiality or protection against a compromised local computer. Windows
DPAPI protects persisted keys for its current-user boundary, not against code
already executing as that user.

An evaluated standard PAKE or high-entropy QR secret, followed by authenticated
encryption with explicit session/replay ownership, remains deferred. Do not
introduce custom PAKE or present this commissioning protocol as equivalent to
TLS, SPAKE2 or a production security audit. Stable device and PC identities can
be retained when that coordinated future protocol is designed.
## One-way encrypted audio channel (plugin 0.6.5 source increment)

```mermaid
sequenceDiagram
  accTitle: Optional voice capture transport and queue outcome
  actor User
  participant Cody as Cody
  participant Receiver as PC audio receiver
  participant Queue as Native Codex queue

  User->>Cody: Start voice input
  Cody->>Receiver: START for followed chat
  Receiver-->>Cody: Accept if peer and chat are current
  loop Bounded PCM window
    Cody->>Receiver: Encrypted PCM block
    Receiver-->>Cody: ACK contiguous prefix
  end
  alt User discards before submission
    User->>Cody: Discard the recording
    Cody->>Receiver: CANCEL
  else User completes Send
    User->>Cody: Confirm Send
    Cody->>Receiver: END
    Receiver-->>Cody: ACK complete audio
    Receiver->>Queue: Submit WAV once<br/>to the same followed chat
    alt Matching native receipt
      Queue-->>Receiver: Confirm queue acceptance
      Receiver-->>Cody: Report queue accepted
    else Missing or mismatched receipt
      Receiver-->>Cody: Report unconfirmed submission
    end
  end
```

The diagram ends at the queue outcome. Audio reception, native queue
acceptance and model consumption are separate milestones.

UDP port 42119 carries a separate one-way enhanced PCM16 mono 16 kHz stream.
An utterance is at most 60 seconds, or 1,920,000 real PCM bytes. The device has a
separate ten-second acknowledgement ring, not a sixty-second recording buffer.
Deliberate shake or a double tap discards a recording; a single tap sends it.
Start/send countdowns admit immediate tap cancellation before native submission.
The header is network-order `!4s6s16s16sIBH`: magic, binary device identity,
16-byte utterance identity, 16-byte authenticated discovery nonce, uint32 sequence,
uint8 kind and uint16 plaintext byte count. Device magic is `CYA1`; PC magic is
`CYA2`. Device kinds are START=1 (sequence zero, the 32-byte SHA-256 chat digest
from authenticated ACTIVITY), DATA=2 (at most 960 PCM bytes), END=3 (no PCM) and
CANCEL=4 (no PCM, new sequence/nonce). PCM bytes are
little-endian int16. Up to four DATA packets may be in flight; START, END and
CANCEL remain individually acknowledged. ACKs carry the highest contiguous
sequence. Retries within the four-packet window never append PCM twice.
Out-of-order PCM is discarded and receives an ACK for the preceding contiguous
prefix; missing blocks are recovered through identical retries after 100 ms.

The utterance key is HMAC-SHA256(link_key,
`cody-audio-v1|<utterance lowercase hex>|<discovery nonce lowercase hex>`).
AES-256-GCM uses the entire 49-byte header as authenticated data, a 16-byte tag
and the 12-byte nonce `DAT1 || uint64(sequence)` for device packets. Retries repeat
identical ciphertext, never different plaintext under the same nonce. PC ACKs
use `ACK1 || uint64(ack counter)` with a strictly increasing counter. ACK plaintext
is `!IB`: acknowledged device sequence plus status START accepted=1, PCM received=2,
whole utterance received=3, native Codex queue accepted=4, failed/cancelled=5 or native
submission unconfirmed=6 or destination rejected=7. An unconfirmed input is
never automatically repeated.

START requires a fresh authenticated CCP peer and a nonce confirmed for that
same active key and CCP endpoint. The PC retains up to eight previous nonces
for up to ten seconds from their original confirmation, so a first START lost
during discovery rotation can be retried byte for byte. This window is shorter
than the 180-second recording retention window. Retained pairing alone never
admits audio. The PC rejects a missing or mismatched chat digest, including legacy
empty START packets. The device waits for START acceptance before admitting PCM.
After preparing an Ask or Live START, the device can cancel before acceptance.
It sends CANCEL as sequence one using the retained endpoint and session key.
If that CANCEL arrives first, the PC validates the discovery nonce with the
same freshness rule as START and retains a terminal identity within its
recording limit. Late START and duplicate CANCEL receive an authenticated
cancelled status and leave the provider closed.
A successful native initialization/thread-read probe for the followed chat is
also required. Selection changes trigger a probe on the delivery worker's next
tick. Periodic refresh is five seconds, with a ten-second maximum age. Closing
the queue client immediately revokes readiness. Each bounded public RPC allows
up to fifteen seconds. A stalled probe does not renew freshness.
This is reachability evidence, not model/audio capability evidence.
Later blocks remain bound to the original endpoint, credential, utterance
and discovery nonce; ordinary CCP challenge rotation does not rekey an active stream.

The device retains every PCM block until its valid acknowledgement. Its ten-second
ring survives repeated temporary CCP liveness losses within the ten-second
allowance from the latest authenticated ACK and fails explicitly on overflow.
The 90-second overall deadline still applies. Recovery requires the same
authenticated credential, original IP and audio endpoint, and the PC's original
in-memory recording. A transmitted END makes later transport failure Unconfirmed.
The four ciphertext slots use at most 4,352 component-owned bytes, not task stack.
The transport service cadence is five milliseconds, with a minimum of one RTOS tick.
The PC binds START to the same genuine followed chat whose title Cody showed.
After END it writes the complete
WAV exclusively and calls the public experimental `thread/queue/add` once, using
that same chat and `clientUserMessageId` equal to the recording ID. A last-moment
chat switch or cancellation prevents admission. The stable ID is correlation,
not an assumption of server deduplication. A matching native receipt publishes
status 4; a lost or mismatched receipt publishes uncertainty without replay.

The queue-only standard stdio app-server permits initialization, `thread/read`,
`thread/queue/list` and `thread/queue/add` only. It never starts/resumes a model
session or answers a native approval. Readiness reuses one owned process rather
than spawning repeatedly. Its `notLoaded` metadata describes this client, not
Desktop's actual active state. The installed native executable is explicit;
there is no loopback endpoint, separate API credential or transcription service.

Status exposes the recording ID, real native queue ID, WAV path and uncertainty
without audio contents. END receipt is not queue acceptance; queue acceptance is
not Desktop consumption, transcription or task completion. The verified synthetic
trace on 15 October preserved the full WAV in chat, while Codex prompt preparation
replaced unsupported audio with the omission placeholder for the model. Physical
recording remains a separate gate. CANCEL cannot revoke queue admission already
in flight; its actual eventual result is returned rather than claiming rollback.
Metadata CCP packets remain authenticated
plaintext; this audio extension does not replace or strengthen the existing pairing
scheme. Cryptographic/wire/physical checks of this source increment remain pending.

## Authenticated device diagnostics

The Cody Companion profile offers one transient device diagnostic screen in
Release and Debug: `character` renders the live character with canonical snapshot
readout for measured CPU utilization, free RAM/PSRAM, FPS, IP and SD status.
`normal` restores the retained route. The facial-channel list was removed to save
device space; `face_channels` is rejected, without a substitute view. Internal
animation channels remain. Wire names do not select a firmware build mode.
No arbitrary command, facial-channel override or settings write is admitted.
The diagnostic overview's local Memory action opens heap details and capacity
bars for internal RAM/PSRAM. This does not add a wire mode or reinterpret scroll;
Back returns to the overview, then the retained route. Existing canonical heap
measurements remain the sole source; bars do not claim block-address order.

After an authenticated READY, Cody advertises `CCP1|DEBUGCAP` with ordered fields
`device`, `pc`, `nonce`, `debug=1`, `proof`. HMAC-SHA256 uses the retained link
key over `debug-cap|device|pc|nonce|1`. This denotes available screens, not Debug
build identity. The broker binds it to the current authenticated endpoint and
live READY nonce; saved pairing without this fresh capability is insufficient.

`CCP1|DEBUG` carries `device`, `pc`, `nonce`, `id`, `mode`, `scroll`, `proof`.
Its HMAC input is `debug|device|pc|nonce|id|mode|scroll`. The request ID is exactly
32 hexadecimal characters. The reserved scroll field must be exactly `0`.
Mode and all fields are validated before mailbox admission.
Both peers bind the operation to current credentials, endpoint and nonce, consume
that nonce once, and require a new authenticated capability before another command.

The four-second mailbox belongs to the existing CCP socket worker. The display
worker takes its immutable projection, validates lifecycle/display readiness and
native layout, and completes that exact request with its original error. Capability
and mailbox service are compiled for the Cody profile in both build modes.
Diagnostic consumers never acquire sensor values independently of the canonical
snapshot. Unmeasured or stale fields remain explicitly unavailable/stale.

`CCP1|DEBUGACK` carries `device`, `pc`, `nonce`, `id`, `mode`, `scroll`, `status`,
`error`, `count`, `proof`. Its HMAC input is
`debug-ack|device|pc|nonce|id|mode|scroll|status|error|count`.
Status is `applied` or `rejected`; error preserves signed `esp_err_t`, and count
is the actual compiled channel count. Missing/stale/retired requests and ambiguous
timeouts never establish success or authorize automatic replay. An authenticated
applied ACK proves worker application, not physical display pixels.


## Authenticated animation preview

After an authenticated READY, the Cody Companion may send the optional
`CCP1|ANIMCAP|device=...|pc=...|nonce=...|animation=1|proof=...`. The HMAC
input is `anim-cap|device|pc|nonce|1`. Capability and request bind the same
current peer endpoint and READY nonce. Each nonce admits one animation request.
A later authenticated READY advertises a fresh capability.

`CCP1|ANIM` has ordered fields `device`, `pc`, `nonce`, `id`, `scene`, `op`,
`proof`. Its HMAC input is `anim|device|pc|nonce|id|scene|op`. The request ID
is 32 lowercase hexadecimal characters. `scene` is one of `idle`, `listening_question`,
`thinking`, `working`, `reply_idea`, `error_exclamation`, `sleep`, `waking`,
`idle_heart`, `idle_sweat`, `error_tension`, `thinking_question` or
`listening_exclamation`. `op` is `select`, `play`, `pause`, `restart` or
`normal`. Select opens that animation paused at zero on an eligible character or
dashboard view. Play and pause require the selected scene, and restart returns to
zero playing. Normal returns to the retained view. Touch, standby, a higher-priority
view or five minutes without a command ends the transient session.

`CCP1|ANIMACK` carries `device`, `pc`, `nonce`, `id`, `scene`, `op`, `status`,
`error`, `proof`. The HMAC input is `anim-ack|device|pc|nonce|id|scene|op|status|error`.
`applied` means the display owner applied the command and completed rendering. `rejected`
carries the actual error. Timeout or lost ACK is ambiguous and is not replayed.
This is a visual preview, never a synthetic hardware observation or Codex state.

---

**VibeWare** Â· Created by Umberto Giacobbi Â· [Cody on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) Â· [VibeWare](https://github.com/umbertotechnopreneur/VibeWare)

> **File name** `CCP1.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-desktop\plugins\cody-codex-plugin\protocol\CCP1.md`<br>
> **Path relative to the repository root** `cody-desktop/plugins/cody-codex-plugin/protocol/CCP1.md`
