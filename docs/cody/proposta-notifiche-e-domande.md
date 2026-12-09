> **File name** `proposta-notifiche-e-domande.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\cody\proposta-notifiche-e-domande.md`<br>
> **Path relative to the repository root** `docs/cody/proposta-notifiche-e-domande.md`

# Cody · Active chats, notifications and questions

**Design proposal for review with Umberto · 5 December 2026**

Open **BOOT → Counters → Credits** and the balance stays on screen while Codex works. Open **Notifications** when you want to see what a particular chat is doing. Only a live question addressed to Cody with choices you can actually send from the device can interrupt either activity.

The existing firmware can bring an informational event to the foreground. During the device check, Cody received reply-ready and PC-approval events several seconds apart. The trace records deliveries. It cannot establish how many screen changes a person saw. The flows below describe the proposed experience. [Current notification behaviour](notifications.md) · [Existing navigation](navigation.md)

## From the menu to one chat

| Step | What appears on Cody | What a tap does |
|---|---|---|
| **1 · Active chats** | Up to five rows show the project icon, project name and chat title. The icon uses the project color configured in Codex, with gray for an unknown color. A chat awaiting a choice on Cody appears first. | Drag vertically to scroll. A scrollbar on the right shows the position. Tap a row to read its recent activity. |
| **2 · Chat** | The project and chat title remain visible. Below them are the current state, its age, and the latest meaningful steps. **Follow** is available in the header area. | Tap **Follow** to receive this chat's subsequent events in Notifications. Opening another chat lets you look around while keeping the subscription. |
| **3 · Following** | The selected chat has a **Following** marker in the picker. Opening Notifications again shows the active-chat picker. | **Choose chat** returns to the same picker. **Follow** on another chat switches the subscription. **Unfollow** goes back to browsing on demand. |
| **4 · Event detail** | A grouped command shows its user-facing activity label, count and outcome when available. A reply shows the original message and the answer from the same turn. | Open a row for details. Back restores the same chat and scroll position. |

**One picker.** **BOOT → Notifications** opens **Active chats**. **BOOT → Codex → Chats** opens the same picker directly. Local Cody notices remain available as a separate source within Notifications. Project icons help recognition. When the PC has no project icon, Cody uses a local project symbol next to the project name. Give the text the widest part of the circle. Let a long chat title wrap and show its full wording in the detail.

**Which chats appear.** List user-facing chats that the PC currently observes working or waiting for input. A finished chat leaves the picker. While its event feed is open, keep the user's place through another chat's question. Show which chat has an outstanding Cody question even when another chat is followed. Order the other rows by recent activity and keep the row under the user's finger stable. If no chats are active, say so. After disconnection, label the last observed activity with its age until the PC confirms a fresh state.

```mermaid
flowchart TD
    M["BOOT menu"] --> N["Notifications"]
    M --> C["Codex / Chats"]
    N -->|"Open active chats"| L["Active chats · project and title"]
    C --> L
    L -->|"Tap chat A"| A["Chat A · fields and recent activity"]
    A -->|"Follow"| S["Chat A · Following"]
    N -->|"Already following A"| S
    S -->|"Open an event"| D["Detail from chat A"]
    D -->|"Back"| S
    S -->|"Choose chat"| L
```

## What the event list looks like

The first line identifies the project. The next identifies the conversation. The centre of the round screen is reserved for two or three short rows at a time. An icon identifies the kind of event and text supplies the meaning. In the following example the project and chat are illustrative. The activity labels come from the owner's screenshot, which supplies no chat identity, timestamps, command count or completion outcome.

| Source label in the example | Display in the selected chat |
|---|---|
| “Ha eseguito comandi” | Terminal icon · **Ran commands**. Fold related executions from the same turn into one row. Add a count only when distinct executions can be identified. |
| “Layer dati e catalogo media” | **Layer dati e catalogo media**. Preserve a meaningful source label. Show it as a step or as command detail according to its reported relationship. |
| “Contesto compattato automaticamente” | Context icon · **Context compacted**. Show once per distinct compaction. |
| “Preparing file metadata catalog” | **Preparing file metadata catalog**. An in-progress label keeps its meaning until an outcome arrives. |

An illustrative pair of device screens follows. Bracketed words stand for local icons. The labels **Cody** and **Media catalogue** illustrate the two levels of identity.

```text
Active chats                      Chat activity
[Project] Cody                    [Project] Cody
  Media catalogue                 Media catalogue
  Working                         Following

[Project] Cody                    [Terminal] Ran commands
  Weekly counters                 [Context]  Context compacted
  Waiting on the PC               [Step]     Preparing file
                                             metadata catalog
```

**Fields in the chat.** Keep project, chat title, state and most recent step visible. A detail can also show last update, current task, command group, outcome, model and context remaining when the PC has evidence for that chat. Credits and weekly allowance belong to Counters. A completed turn pairs the originating user message with its actual answer. If either excerpt is missing, the detail says which one is unavailable.

**Subscription scope.** The PC owns the selected chat ID for each paired Cody. Use the native chat ID for filtering, including when two chats have the same title or belong to the same project. The selected chat's activity view only contains events with verified membership in that chat. An update to a PR uses its repository and PR number for grouping within that view. A project-level event with no chat association can remain in the source's own section. Changing the subscription changes the activity feed. It leaves the desktop's open conversation, counter selection and voice destination alone. A reconnect resumes the selected subscription.

## When a question arrives

```mermaid
flowchart LR
    A["Credits, or chat A at a particular row"] -->|"Chat B needs a choice on Cody"| B["? · project B and chat title"]
    B -->|"Automatically"| C["Question and choices"]
    C -->|"Tap a choice"| D["Review and send"]
    D --> E["Await recipient confirmation"]
    E -->|"Confirmed"| F["Reply received"]
    F -->|"Automatically"| G["Restore previous view and position"]
    E -->|"Connection interrupted"| H["Delivery pending"]
    H -->|"Reconnect with the same question ID"| E
```

A question from any chat explicitly addressed to Cody takes priority, including an unfollowed chat. Answering B leaves the subscription to A in place. A second question waits until the first has finished. A withdrawn or expired question closes and releases the screen. A reply-ready event, a completed command, a PR change and an approval that requires action on the PC are silent. If an update arrives while reading a list, the current row stays in view and new activity becomes available at the top.

## What the PC sends

```mermaid
flowchart TB
    H["PC · Codex and integrations"] -->|"Observed identities, labels and outcomes"| B["PC plugin · group and sanitise"]
    B -->|"Project, title and state by chat ID"| L["Cody · Active chats picker"]
    L -->|"Read this chat or follow this chat"| B
    B -->|"Typed rows and requested detail for that chat"| V["Cody · Chat activity"]
    B -->|"Actionable question, ID and choices"| Q["Cody · Full-screen question"]
    Q -->|"Choice and question ID"| B
    B -->|"Recipient confirmation"| Q
```

- **Project and event icons.** The PC supplies a known project icon reference when available, plus an event type such as command, context, reply or check result. Cody renders the corresponding local symbol. A generic icon covers unknown types. Each status also has a readable label.
- **Useful text.** Use user-facing labels, remove markup and control characters, and shorten on word boundaries. For an identified failed check, show **Windows build failed**. Without a check name, show **A check failed**. Raw commands, console output and full history stay with their source on the PC.
- **Grouping and read state.** Group repeated phases by chat, turn and operation. A semantic change such as failure updates its row. Replaying a revision leaves unread counts unchanged. **Got it** marks the displayed revision read. A newer revision that arrives during reading remains unread.
- **Traffic and reliability.** Fetch the directory or recent history when opened. For the followed chat, group updates on the PC and send a compact change when useful. Keep counters quiet and refresh unread state on menu entry. A retry reuses the event or question ID. Packet receipt, voluntary reading and recipient confirmation remain separate.

## Trade-offs to review

| Proposed choice | Benefit | Cost or alternative |
|---|---|---|
| **One followed chat per Cody, with on-demand browsing of any active chat** | Every activity row has an obvious origin. Checking another conversation takes one tap and leaves the original feed in place. | Following two concurrent projects requires switching. Subscribing to several would need a per-chat unread count and an extra navigation decision. |
| **An explicit Follow action** | Opening a chat out of curiosity leaves the subscription intact. | Following for the first time costs one extra tap. Selecting and following in a single tap would remove that tap and would switch the subscription on every visit. |
| **Recent meaningful steps plus the latest reply** | The screenshot's useful activity fits the round display. Each reply opens with the user's message and the answer from the same turn. | Full transcripts and earlier answers are easier to read on the PC. |
| **Current result for a PR and silence on Counters** | One row can turn from failed to passed without interrupting the user. The menu can show a fresh unread count when the PC is reachable. | A transient failure disappears from the summary. A PC approval or a background result waits until the user opens the relevant section. |

## Acceptance scenarios for the proposal

| Scenario | Expected experience |
|---|---|
| Follow A. A and B share the same project and title. Both run commands. | The IDs keep the two histories distinct. Only A updates the subscribed feed. Opening B explicitly shows only B. |
| Read a row in A. B sends a question that can be answered on Cody. | B's project and chat title appear with the question mark. After a confirmed answer, the same row in A returns and A is still followed. |
| Leave Credits open during twenty updates to a PR and several replies. | No informational sound or interruption. Opening Notifications shows the active chats. Opening the relevant chat shows its grouped events. |
| Switch from A to B just as a delayed update for A arrives. | The open feed continues showing B. The late update belongs to A's history. Back restores the previous list position. |
| Disconnect during a question or while following a chat, then reconnect. | A retransmitted question appears once, its confirmation refers to the original ID, and seen revisions stay seen. The selected chat resumes. The last counter value shows its age until fresh data arrives. |

> **File name** `proposta-notifiche-e-domande.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\cody\proposta-notifiche-e-domande.md`<br>
> **Path relative to the repository root** `docs/cody/proposta-notifiche-e-domande.md`
