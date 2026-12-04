"""Cody Voice desktop window for a same-user, local companion broker."""

from concurrent.futures import ThreadPoolExecutor
from datetime import datetime
import tkinter as tk
from tkinter import messagebox, ttk

import ccp_runtime as runtime

MODES = {"note": "Work notes", "ask": "Ask Cody", "live": "Live conversation"}
STATES = {"queued": "Waiting", "transcribed": "Drafting", "review": "Review", "confirmed": "Saved"}


class VoiceClient:
    # No parameters. Runs on the panel worker and reuses the authenticated broker.
    def __init__(self):
        self.secret = None

    # operation: An exact local voice route or an MCP tool call.
    # payload: JSON parameters for that route.
    # Raises transport, setup and broker errors.
    def call(self, operation, payload):
        if self.secret is None:
            self.secret = runtime.ensure_runtime()
        try:
            return runtime.exchange(operation, payload, self.secret, timeout=8)
        except (OSError, RuntimeError) as error:
            # The next user request or read may reconnect. Never repeat a write on timeout.
            self.secret = None
            if operation == "voice/settings/read" and str(error) == "Unknown CCP local operation":
                raise RuntimeError("Reload the Cody companion plugin from this worktree to enable Voice.") from error
            raise

    # name: Exact work-note tool suffix.
    # arguments: Identity, revision and fields accepted by that tool.
    # Raises RuntimeError for a structured broker rejection or unexpected reply.
    def note(self, name, arguments):
        response = self.call("mcp", {"jsonrpc": "2.0", "id": "cody-voice-panel", "method": "tools/call",
                                     "params": {"name": "ccp_work_note_" + name, "arguments": arguments}})
        result = response.get("result", {})
        value = result.get("structuredContent")
        if result.get("isError") or not isinstance(value, dict):
            raise RuntimeError((value or {}).get("error", "The broker could not complete the work-note request"))
        return value


# panel: Current confirmed broker projection.
# mode: Exact voice feature.
# Returns the observable status, without assuming local speaker playback.
def mode_status(panel, mode):
    if not panel["enabled"][mode]:
        return "Off"
    if not panel["audio_available"]:
        return panel["audio_error"] or "Audio receiver unavailable"
    if not panel["connected"]:
        return "Wake your paired Cody" if panel["paired"] else "Pair a Cody"
    if mode == "note":
        return "Ready" if panel["api_key_available"] else "Can record · API key needed to process notes"
    if panel[mode + "_error"]:
        return panel[mode + "_error"]
    active = [item for item in panel["active"] if item["mode"] == mode]
    listening = any(not item["input_ended"] for item in active)
    if any(item["reply_streaming"] for item in active):
        return "Listening · Streaming reply" if listening else "Streaming reply"
    if active:
        return "Listening" if listening else "Waiting for response"
    if not panel["followed_chat"]:
        return "Start a chat in Codex"
    if not panel["context_available"]:
        return "Ready · Context data unavailable"
    return "Ready"


class VoicePanel:
    # window: Desktop window and sole owner of its Tk controls.
    # client: Same-user broker transport (replaceable by a synthetic client in checks).
    def __init__(self, window, client):
        self.window, self.client = window, client
        self.worker = ThreadPoolExecutor(max_workers=1, thread_name_prefix="Cody-voice-panel")
        self.pending = None
        self.pending_read = False
        self.note = None
        self.cursor = None
        self.page = []
        self.selected_actions = []
        self.loading = False
        self.settings = None
        self.window.title("Cody Voice")
        self.window.geometry("1030x690")
        self.window.minsize(770, 560)
        self.window.protocol("WM_DELETE_WINDOW", self.close)
        shell = ttk.Frame(window, padding=(22, 18))
        shell.pack(expand=True, fill="both")
        header = ttk.Frame(shell)
        header.pack(fill="x", pady=(0, 12))
        ttk.Label(header, text="Voice", font=("TkDefaultFont", 21, "bold")).pack(side="left")
        self.connection = tk.StringVar(value="Connecting to Cody")
        ttk.Label(header, textvariable=self.connection).pack(side="right")
        self.tabs = ttk.Notebook(shell)
        self.tabs.pack(expand=True, fill="both")
        self.notes_tab = ttk.Frame(self.tabs, padding=12)
        self.settings_tab = ttk.Frame(self.tabs, padding=16)
        self.tabs.add(self.notes_tab, text="Work notes")
        self.tabs.add(self.settings_tab, text="Voice settings")
        self.build_notes()
        self.build_settings()
        self.message = tk.StringVar()
        ttk.Label(shell, textvariable=self.message, wraplength=720, justify="left").pack(fill="x", pady=(8, 0))
        self.tabs.bind("<<NotebookTabChanged>>", self.tab_changed)
        self.window.after(0, self.refresh)
        self.window.after(5000, self.poll)

    # No parameters. Builds the two panes and keyboard-reachable review controls.
    def build_notes(self):
        split = ttk.Panedwindow(self.notes_tab, orient="horizontal")
        split.pack(expand=True, fill="both")
        inbox = ttk.Frame(split, padding=(0, 0, 10, 0))
        review = ttk.Frame(split, padding=(12, 0, 0, 0))
        split.add(inbox, weight=1)
        split.add(review, weight=3)
        ttk.Label(inbox, text="Inbox", font=("TkDefaultFont", 13, "bold")).pack(anchor="w", pady=(0, 8))
        note_list = ttk.Frame(inbox)
        note_list.pack(expand=True, fill="both")
        self.tree = ttk.Treeview(note_list, columns=("status",), show="tree headings", selectmode="browse", height=12)
        self.tree.heading("#0", text="Note", anchor="w")
        self.tree.heading("status", text="Status", anchor="w")
        self.tree.column("#0", width=165, minwidth=100)
        self.tree.column("status", width=82, minwidth=70, stretch=False)
        self.tree.pack(side="left", expand=True, fill="both")
        notes_scroll = ttk.Scrollbar(note_list, orient="vertical", command=self.tree.yview)
        notes_scroll.pack(side="right", fill="y")
        self.tree.configure(yscrollcommand=notes_scroll.set)
        self.tree.bind("<<TreeviewSelect>>", self.select_note)
        navigation = ttk.Frame(inbox)
        navigation.pack(fill="x", pady=(8, 0))
        ttk.Button(navigation, text="Refresh", command=self.reload_inbox).pack(side="left")
        self.older = ttk.Button(navigation, text="Load older", command=self.load_older, state="disabled")
        self.older.pack(side="right")
        ttk.Label(review, text="Title").pack(anchor="w")
        self.title = tk.StringVar()
        self.title_entry = ttk.Entry(review, textvariable=self.title)
        self.title_entry.pack(fill="x", pady=(2, 8))
        fields = ttk.Notebook(review)
        fields.pack(expand=True, fill="both")
        self.transcript = self.text_page(fields, "Transcript")
        self.summary = self.text_page(fields, "Summary")
        self.original = self.text_page(fields, "Original transcript")
        ttk.Label(review, text="Proposed actions", font=("TkDefaultFont", 11, "bold")).pack(anchor="w", pady=(12, 4))
        action_row = ttk.Frame(review)
        action_row.pack(fill="x")
        self.actions = tk.Listbox(action_row, height=4, exportselection=False)
        self.actions.pack(side="left", expand=True, fill="both")
        action_scroll = ttk.Scrollbar(action_row, orient="vertical", command=self.actions.yview)
        action_scroll.pack(side="right", fill="y")
        self.actions.configure(yscrollcommand=action_scroll.set)
        self.actions.bind("<<ListboxSelect>>", self.action_selected)
        self.actions.bind("<space>", self.toggle_action_event)
        self.evidence = tk.StringVar()
        ttk.Label(review, textvariable=self.evidence, wraplength=450, justify="left").pack(anchor="w", pady=(5, 0))
        actions = ttk.Frame(review)
        actions.pack(fill="x", pady=5)
        self.keep = ttk.Button(actions, text="Keep / skip", command=self.toggle_action)
        self.keep.pack(side="left")
        self.edit_action_button = ttk.Button(actions, text="Edit action", command=self.edit_action)
        self.edit_action_button.pack(side="left", padx=6)
        self.copy = ttk.Button(actions, text="Copy actions", command=self.copy_actions)
        self.copy.pack(side="right")
        self.note_status = tk.StringVar()
        ttk.Label(review, textvariable=self.note_status, wraplength=500, justify="left").pack(anchor="w", pady=(8, 0))
        commands = ttk.Frame(review)
        commands.pack(fill="x", pady=(8, 0))
        self.discard = ttk.Button(commands, text="Discard", command=self.discard_note)
        self.discard.pack(side="left")
        self.retry = ttk.Button(commands, text="Retry", command=lambda: self.mutate("retry"))
        self.retry.pack(side="left", padx=6)
        self.approve = ttk.Button(commands, text="Save approved note", command=self.approve_note)
        self.approve.pack(side="right")
        self.regenerate = ttk.Button(commands, text="Regenerate summary", command=self.regenerate_note)
        self.regenerate.pack(side="right", padx=6)
        self.render_note(None)

    # book: Notebook that hosts a scrollable text view.
    # caption: Accessible tab title.
    def text_page(self, book, caption):
        frame = ttk.Frame(book)
        text = tk.Text(frame, height=8, wrap="word", padx=9, pady=7, undo=True)
        scroll = ttk.Scrollbar(frame, orient="vertical", command=text.yview)
        text.configure(yscrollcommand=scroll.set)
        text.pack(side="left", expand=True, fill="both")
        scroll.pack(side="right", fill="y")
        book.add(frame, text=caption)
        return text

    # No parameters. Three flat preference rows share one live broker projection.
    def build_settings(self):
        self.toggles, self.mode_labels, self.switches = {}, {}, {}
        for mode, label in MODES.items():
            row = ttk.Frame(self.settings_tab)
            row.pack(fill="x", pady=10)
            self.toggles[mode] = tk.BooleanVar()
            switch = ttk.Checkbutton(row, text=label, variable=self.toggles[mode],
                                     command=lambda selected=mode: self.toggle_mode(selected))
            switch.pack(anchor="w")
            switch.state(["disabled"])
            self.switches[mode] = switch
            self.mode_labels[mode] = tk.StringVar(value="Connecting")
            ttk.Label(row, textvariable=self.mode_labels[mode], wraplength=630).pack(anchor="w", padx=23, pady=(3, 0))
            ttk.Separator(self.settings_tab).pack(fill="x")
        self.chat_label = tk.StringVar()
        ttk.Label(self.settings_tab, textvariable=self.chat_label, wraplength=650).pack(anchor="w", pady=(16, 0))
        ttk.Label(self.settings_tab, text="Enabled voice features use the OpenAI API from your PC.",
                  wraplength=620).pack(anchor="w", pady=(12, 0))

    # task: Callable executed off the UI thread.
    # done: UI-thread result handler.
    # background: Whether this is a passive refresh that preserves current error feedback.
    # Returns whether the read or mutation was accepted by the local window.
    def submit(self, task, done, *, background=False):
        if self.pending is not None:
            return False
        if not background:
            self.message.set("")
        self.pending_read = background
        self.pending = self.worker.submit(task)
        self.update_controls()
        self.window.after(35, lambda: self.complete(done))
        return True

    # done: UI-thread result handler for the current asynchronous operation.
    def complete(self, done):
        if not self.pending.done():
            self.window.after(35, lambda: self.complete(done))
            return
        future, self.pending = self.pending, None
        try:
            done(future.result())
        except (OSError, RuntimeError, ValueError) as error:
            self.message.set(str(error))
            if self.pending_read or self.settings is None:
                self.settings = None
                self.connection.set("Companion service unavailable")
        self.update_controls()

    # No parameters. Refreshes status on either tab without replacing unsaved edits.
    def refresh(self):
        note_id = self.note["note_id"] if self.note and self.note["status"] in ("queued", "transcribed") and not self.dirty() else None
        show_notes = self.tabs.index("current") == 0
        update_inbox = show_notes and len(self.page) <= 20
        # No parameters. Uses the same snapshot and note tools as interactive operations.
        def fetch():
            status = self.client.call("voice/settings/read", {})
            listing = self.client.note("list", {"limit": 20}) if update_inbox else None
            detail = self.client.note("read", {"note_id": note_id}) if note_id else None
            return status, listing, detail
        # result: Confirmed status, optional inbox page and optional processing update.
        def apply(result):
            status, listing, detail = result
            self.render_settings(status)
            if listing is not None:
                self.show_page(listing, append=False)
            if detail and self.note and detail["note_id"] == self.note["note_id"] and not self.dirty():
                if detail["revision"] != self.note["revision"] or detail["processing"] != self.note["processing"]:
                    self.render_note(detail)
        self.submit(fetch, apply, background=True)

    # No parameters. Keeps polling independent of worker duration and Tk layout.
    def poll(self):
        self.refresh()
        self.window.after(5000, self.poll)

    # event: Notebook selection notification.
    def tab_changed(self, event):
        self.refresh()

    # status: Authoritative broker preference and readiness projection.
    def render_settings(self, status):
        self.settings = status
        count = status["connected"]
        self.connection.set("Cody connected" if count == 1 else f"{count} devices connected" if count else "Cody offline")
        self.chat_label.set(("Followed chat · " + (status["chat_title"] or "Active chat")) if status["followed_chat"] else "No followed Codex chat")
        for mode in MODES:
            self.toggles[mode].set(status["enabled"][mode])
            self.mode_labels[mode].set(mode_status(status, mode))

    # mode: Toggle changed through a specific settings row.
    def toggle_mode(self, mode):
        desired = self.toggles[mode].get()
        self.toggles[mode].set(self.settings["enabled"][mode])
        self.submit(lambda: self.client.call("voice/settings/set", {"mode": mode, "enabled": desired}), self.render_settings)

    # No parameters. Refresh both panes so the operator can recover from a stale revision.
    def reload_inbox(self):
        if self.pending or (self.dirty() and not messagebox.askyesno(
                "Discard edits?", "Refresh this note and discard the edits on this screen?", parent=self.window)):
            return
        note_id = self.note["note_id"] if self.note else None
        # No parameters. Reads the newest page and preserves selection while the note exists.
        def fetch():
            listing = self.client.note("list", {"limit": 20})
            detail = None
            if note_id:
                try:
                    detail = self.client.note("read", {"note_id": note_id})
                except RuntimeError as error:
                    if str(error) != "Unknown work note":
                        raise
            return listing, detail if detail and detail["status"] != "discarded" else None
        # result: Fresh inbox page and selected note, if it still exists.
        def apply(result):
            listing, detail = result
            self.render_note(detail)
            self.show_page(listing, append=False)
            if detail and self.tree.exists(note_id):
                self.tree.selection_set(note_id)
        self.submit(fetch, apply)

    # No parameters. Extends the inbox with the next broker page.
    def load_older(self):
        if self.cursor is None:
            return
        arguments = {"limit": 20, "before": self.cursor}
        self.submit(lambda: self.client.note("list", arguments), lambda data: self.show_page(data, append=True))

    # data: Bounded listing and continuation cursor.
    # append: Preserve older pages or replace the view with a fresh first page.
    def show_page(self, data, append):
        selection = self.note["note_id"] if self.note else None
        self.cursor = data["next_before"]
        self.page = self.page + data["notes"] if append else data["notes"]
        self.loading = True
        existing = set(self.tree.get_children())
        for row in self.page:
            key = row["note_id"]
            stamp = datetime.fromtimestamp(row["created_at"]).strftime("%d %b, %H:%M")
            values = (("Retry" if row["error"] else STATES.get(row["status"], row["status"])),)
            if key in existing:
                self.tree.item(key, text=row["title"] or stamp, values=values)
                existing.remove(key)
            else:
                self.tree.insert("", "end", iid=key, text=row["title"] or stamp, values=values)
        for item in existing:
            if item != selection:
                self.tree.delete(item)
        for index, row in enumerate(self.page):
            self.tree.move(row["note_id"], "", index)
        self.loading = False
        if data["worker_error"]:
            self.message.set(data["worker_error"])

    # event: Inbox selection notification.
    def select_note(self, event):
        selection = self.tree.selection()
        previous = self.note["note_id"] if self.note else None
        if self.loading or not selection or selection[0] == previous:
            return
        if self.pending or (self.dirty() and not messagebox.askyesno(
                "Discard edits?", "Open another note and discard the edits on this screen?", parent=self.window)):
            if previous and self.tree.exists(previous):
                self.tree.selection_set(previous)
            else:
                self.tree.selection_remove(*selection)
            return
        self.submit(lambda: self.client.note("read", {"note_id": selection[0]}), self.render_note)

    # note: Full revision-bound note projection, or None when no note is selected.
    def render_note(self, note):
        self.note = note
        draft = (note.get("draft") or {}) if note else {}
        self.title.set(draft.get("title", ""))
        self.selected_actions = [(True, dict(action)) for action in draft.get("actions", [])]
        content = ((self.transcript, note.get("transcript") if note else ""),
                   (self.summary, draft.get("summary")),
                   (self.original, note.get("original_transcript") if note else ""))
        for widget, value in content:
            widget.configure(state="normal")
            widget.delete("1.0", "end")
            widget.insert("1.0", value or "")
            widget.edit_reset()
        self.update_actions()
        status = ("Choose a note to review." if note is None else note.get("error") or
                  ("Processing" if note["processing"] else STATES.get(note["status"], note["status"])))
        self.note_status.set(status)
        self.update_controls()

    # No parameters. Preserves the current action selection across edits.
    def update_actions(self):
        selection = self.actions.curselection()
        self.actions.delete(0, "end")
        for kept, action in self.selected_actions:
            self.actions.insert("end", ("Keep  " if kept else "Skip  ") + action["text"])
        if selection and selection[0] < len(self.selected_actions):
            self.actions.selection_set(selection[0])
        self.action_selected()

    # event: Optional list selection notification.
    def action_selected(self, event=None):
        selection = self.actions.curselection()
        action = self.selected_actions[selection[0]][1] if selection else None
        parts = [item for item in (action["owner"], action["due"], action["evidence"]) if item] if action else []
        self.evidence.set("  ·  ".join(parts))
        self.update_controls()

    # event: Keyboard Space on the proposed action list.
    def toggle_action_event(self, event):
        self.toggle_action()
        return "break"

    # No parameters. Keep/skip selection is local until approval.
    def toggle_action(self):
        if self.note and self.note["status"] == "review" and self.actions.curselection() and self.pending is None:
            index = self.actions.curselection()[0]
            kept, action = self.selected_actions[index]
            self.selected_actions[index] = (not kept, action)
            self.update_actions()

    # No parameters. The model's quoted source remains visible while editing action fields.
    def edit_action(self):
        index = self.actions.curselection()[0]
        kept, action = self.selected_actions[index]
        dialog = tk.Toplevel(self.window, padx=16, pady=12)
        dialog.title("Edit action")
        dialog.transient(self.window)
        fields = {}
        for key, label in (("text", "Action"), ("owner", "Owner"), ("due", "Due")):
            ttk.Label(dialog, text=label).pack(anchor="w")
            fields[key] = ttk.Entry(dialog, width=60)
            fields[key].insert(0, action[key] or "")
            fields[key].pack(fill="x", pady=(0, 8))
        ttk.Label(dialog, text=action["evidence"], wraplength=420).pack(fill="x", pady=(0, 8))
        # No parameters. Accepts the explicitly edited action and closes the modal.
        def save():
            values = {key: field.get().strip() or None for key, field in fields.items()}
            if not values["text"]:
                fields["text"].focus_set()
                return
            self.selected_actions[index] = (kept, {**action, **values})
            self.update_actions()
            dialog.destroy()
        ttk.Button(dialog, text="Cancel", command=dialog.destroy).pack(side="left")
        ttk.Button(dialog, text="Apply", command=save).pack(side="right")
        dialog.bind("<Escape>", lambda event: dialog.destroy())
        dialog.grab_set()
        fields["text"].focus_set()

    # No parameters. Returns the reviewed fields, excluding skipped actions.
    def draft(self):
        return {"title": self.title.get().strip(), "summary": self.summary.get("1.0", "end-1c").strip(),
                "actions": [action for kept, action in self.selected_actions if kept]}

    # No parameters. Unsaved edits block automatic detail replacement.
    def dirty(self):
        if not self.note or self.note["status"] not in ("review", "transcribed"):
            return False
        changed = self.transcript.get("1.0", "end-1c").strip() != (self.note["transcript"] or "")
        return changed or (self.note["status"] == "review" and self.draft() != self.note["draft"])

    # No parameters. Copies only requested action text for subsequent use.
    def copy_actions(self):
        lines = ["- " + action["text"] + (" · " + action["owner"] if action["owner"] else "") +
                 (" · " + action["due"] if action["due"] else "") for kept, action in self.selected_actions if kept]
        if lines:
            self.window.clipboard_clear()
            self.window.clipboard_append("\n".join(lines))
            self.message.set("Actions copied")

    # No parameters. Commits the exact reviewed draft and transcript in one transaction.
    def approve_note(self):
        self.mutate("confirm", {"transcript": self.transcript.get("1.0", "end-1c").strip(), "draft": self.draft()})

    # No parameters. A changed transcript regenerates its draft using the existing broker worker.
    def regenerate_note(self):
        self.mutate("edit", {"transcript": self.transcript.get("1.0", "end-1c").strip()})

    # No parameters. Explicit confirmation precedes deletion of the stored content.
    def discard_note(self):
        if messagebox.askyesno("Discard note?", "Delete this note and its transcript?", parent=self.window):
            self.mutate("discard")

    # operation: Exact work-note mutation selected by the user.
    # changes: Optional user-reviewed text or draft fields.
    def mutate(self, operation, changes=None):
        note_id = self.note["note_id"]
        data = {"note_id": note_id, "revision": self.note["revision"], **(changes or {})}
        # No parameters. Reads the result following the revision-bound mutation.
        def work():
            self.client.note(operation, data)
            detail = None if operation == "discard" else self.client.note("read", {"note_id": note_id})
            return detail, self.client.note("list", {"limit": 20})
        # result: Updated detail and refreshed inbox page.
        def apply(result):
            detail, listing = result
            self.render_note(detail)
            self.show_page(listing, append=False)
        self.submit(work, apply)

    # No parameters. Enables only operations allowed for the selected revision.
    def update_controls(self):
        if not hasattr(self, "approve"):
            return
        busy = self.pending is not None
        status = self.note["status"] if self.note else ""
        editable = status in ("review", "transcribed") and (not busy or self.pending_read)
        draftable = status == "review" and not busy
        selected = bool(self.actions.curselection())
        self.transcript.configure(state="normal" if editable else "disabled")
        self.original.configure(state="disabled")
        draft_fields_enabled = status == "review" and (not busy or self.pending_read)
        self.summary.configure(state="normal" if draft_fields_enabled else "disabled")
        self.title_entry.configure(state="normal" if draft_fields_enabled else "readonly")
        for widget, enabled in ((self.approve, draftable), (self.keep, draftable and selected),
                                (self.edit_action_button, draftable and selected),
                                (self.copy, any(kept for kept, _ in self.selected_actions)),
                                (self.regenerate, editable and not busy),
                                (self.discard, bool(status) and not busy and status != "discarded"),
                                (self.retry, not busy and self.note and self.note.get("error") and status in ("queued", "transcribed")),
                                (self.older, not busy and self.cursor is not None)):
            widget.state(["!disabled" if enabled else "disabled"])
        for switch in getattr(self, "switches", {}).values():
            switch.state(["!disabled" if self.settings and not busy else "disabled"])

    # No parameters. Preserves a pending write and confirms intentional loss of unsaved edits.
    def close(self):
        if self.pending:
            self.message.set("Wait for the current operation to finish.")
            return
        if self.dirty() and not messagebox.askyesno("Discard edits?", "Close without saving these edits?", parent=self.window):
            return
        self.worker.shutdown(wait=False, cancel_futures=True)
        self.window.destroy()


# No parameters. Opens the desktop panel with the installed system Tk.
def main():
    window = tk.Tk()
    VoicePanel(window, VoiceClient())
    window.mainloop()


if __name__ == "__main__":
    main()
