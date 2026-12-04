"""Drive a paired SIMULATED Cody with two real chat observations and one explicitly scoped live question."""

import ctypes
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import sys
import time
import tkinter as tk

from PIL import Image, ImageDraw, ImageFont, ImageTk

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "cody-desktop/plugins/cody-codex-plugin/mcp"))
from ccp_interactions import EventKind, encode_payload
from cody_ccp_simulator import LinkState, SimulatorEndpoint
from cody_live_chat_source import import_chats

REPLY_CALLBACK = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_char_p, ctypes.c_char_p)
DISMISS_CALLBACK = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_char_p)


# captures: Ordered native frames and their short human labels.
# directory: Isolated artefact directory for this run.
# observed_at: Local date of the two journal observations shown before the live question.
# Raises on an unreadable capture or a failed output write.
def storyboard(captures, directory, observed_at):
    sheet = Image.new("RGB", (1398, 1582), "#171c23")
    draw = ImageDraw.Draw(sheet)
    try:
        font = ImageFont.truetype("segoeui.ttf", 21)
    except OSError:
        font = ImageFont.load_default(size=21)
    recorded = f"Attività delle chat del {observed_at:%d/%m/%Y} alle {observed_at:%H:%M:%S} (UTC{observed_at:%z})"
    draw.text((28, 21), "Cody Studio   /   Chat ed eventi", font=font, fill="#edf2ff", anchor="lm")
    draw.text((28, 55), recorded + "   ·   Domanda, risposta e conferma in diretta nel simulatore",
              font=font, fill="#becad7", anchor="lm")
    # Crop with a supersampled panel mask. Source framebuffers stay untouched.
    scale = 3
    alpha = Image.new("L", (466 * scale, 466 * scale), 0)
    ImageDraw.Draw(alpha).ellipse((0, 0, alpha.width - 1, alpha.height - 1), fill=255)
    alpha = alpha.resize((466, 466), Image.Resampling.LANCZOS)
    bezel = Image.new("RGBA", (466 * scale, 466 * scale))
    ImageDraw.Draw(bezel).ellipse((0, 0, bezel.width - 1, bezel.height - 1),
                                  outline=(112, 123, 135, 255), width=scale)
    bezel = bezel.resize((466, 466), Image.Resampling.LANCZOS)
    sequence = []
    for i, (filename, label) in enumerate(captures):
        x, y = (i % 3) * 466, 82 + (i // 3) * 500
        with Image.open(directory / (filename + ".png")) as native:
            screen = native.convert("RGB")
        panel = Image.new("RGB", (466, 466), "#171c23")
        panel.paste(screen, (0, 0), alpha)
        panel.paste(bezel, (0, 0), bezel)
        sheet.paste(panel, (x, y))
        draw.text((x + 233, y + 479), label, font=font, anchor="mm", fill="#edf2ff")
        frame = Image.new("RGB", (466, 539), "#171c23")
        frame.paste(panel, (0, 0))
        frame_draw = ImageDraw.Draw(frame)
        frame_draw.text((233, 484), label, font=font, anchor="mm", fill="#edf2ff")
        legend = (f"Attività registrate · {observed_at:%d/%m %H:%M}" if i < 3 or i == 8
                  else "Domanda in diretta · Cody Studio")
        frame_draw.text((233, 515), legend, font=font, anchor="mm", fill="#a8b7c8")
        sequence.append(frame)
    sheet.save(directory / "chat-flow.png")
    sequence[0].save(directory / "chat-flow.webp", save_all=True, append_images=sequence[1:],
                     duration=[1800, 1800, 2300, 1500, 2000, 1800, 1400, 1500, 2600], loop=0,
                     lossless=True, method=4)


# device: Native display and genuine touch input boundary.
# directory: Current worker's own working and capture directory.
# navigate, capture, tap, swipe: Existing native navigation helpers.
# not_now: Simulated first-use entry point leading to the real BOOT menu.
# Raises on unavailable evidence, pairing, delivery, hidden controls or incorrect restoration.
def exercise_live_chat_flow(device, directory, navigate, capture, tap, swipe, not_now):
    chats = import_chats(device.api)
    a, b = chats
    observed_at = datetime.fromtimestamp(a["observed"], timezone.utc).astimezone()
    source_caption = f"Chat activity as observed at {observed_at:%H:%M:%S %z}"
    endpoint = SimulatorEndpoint(native_api=device.api)
    bind = device.api.cody_host_bind_chat_reply
    bind.argtypes, bind.restype = [REPLY_CALLBACK], None
    bind_dismiss = device.api.cody_host_bind_chat_dismiss
    bind_dismiss.argtypes, bind_dismiss.restype = [DISMISS_CALLBACK], None
    publish = device.api.cody_host_publish_chat_event
    publish.argtypes = [ctypes.c_bool, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_bool]
    publish.restype = ctypes.c_int
    read = device.api.cody_host_chat_view
    read.argtypes = [ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint64),
                     ctypes.POINTER(ctypes.c_uint64), ctypes.POINTER(ctypes.c_uint32),
                     ctypes.POINTER(ctypes.c_uint64), ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]
    read.restype = ctypes.c_int
    if sys.platform == "win32" and "windowsapps" in (p.lower() for p in Path(sys.executable).parts):
        # Tcl 8.6 cannot stat the packaged Python's redirected install path
        # with ordinary Win32 spelling. Use the installed libraries in place.
        scripts = Path(sys.executable).parent / "tcl"
        for variable, family, version in (("TCL_LIBRARY", "tcl", tk.TclVersion), ("TK_LIBRARY", "tk", tk.TkVersion)):
            library = Path(os.environ.get(variable, scripts / f"{family}{version}"))
            if "windowsapps" in (p.lower() for p in library.parts) and not library.as_posix().startswith("//?/"):
                os.environ[variable] = "//?/" + library.as_posix()
    window = tk.Tk()
    window.title("Cody Studio · SIMULATED · Live chats")
    banner = tk.Label(window, text="Starting authenticated loopback peer", font=("Segoe UI", 12))
    banner.pack()
    panel = tk.Label(window, background="black", width=0, height=0)
    panel.pack()
    retry = tk.Button(window, text="Show a new pairing code", command=lambda: endpoint.act("pair"))
    stopped = False
    def close():
        nonlocal stopped
        stopped = True
    window.protocol("WM_DELETE_WINDOW", close)
    endpoint.start()
    target = ""
    signature = None
    sent = []
    seen = []
    frames = []

    # request, choice: Exact IDs selected by the native question owner following a physical-style tap.
    # A changed ticket or missing link remains an error and never sends a reply to the physical peer.
    @REPLY_CALLBACK
    def send(request, choice):
        try:
            identity, selected = request.decode("ascii"), choice.decode("ascii")
            if identity != target or selected != "return":
                return 0x103
            endpoint.reply(selected, expected_id=identity)
            sent.append((identity, selected))
            return 0
        except (OSError, RuntimeError, ValueError):
            return 0x103

    # request: Native terminal ticket. The loopback transaction validates terminal state and ownership.
    @DISMISS_CALLBACK
    def dismiss(request):
        try:
            identity = request.decode("ascii")
            if identity != target:
                return 0x103
            endpoint.dismiss_event(identity)
            return 0
        except (OSError, RuntimeError, ValueError) as error:
            print(f"Terminal dismissal failed ({type(error).__name__}): {error}", flush=True)
            return 0x103

    # Returns the retired browser identity and stable row keys. A modal has no browser state.
    def view():
        route, index, count = ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32()
        opened, followed = ctypes.c_uint64(), ctypes.c_uint64()
        rows = (ctypes.c_uint64 * 3)()
        err = read(ctypes.byref(route), ctypes.byref(opened), ctypes.byref(followed), ctypes.byref(index),
                   rows, len(rows), ctypes.byref(count))
        if err == 0x105:
            return None
        if err:
            raise RuntimeError(f"Cannot inspect native chat view ({err:#x})")
        return (route.value, opened.value, followed.value, index.value, tuple(rows[:count.value]))

    # pump: Update the dedicated Studio window and project the authenticated loopback transaction.
    # Pairing codes appear only on screen. The shared peer never receives a value printed by this check.
    def pump():
        nonlocal signature
        snapshot, visible_code = endpoint.observe()
        online = snapshot.state == LinkState.CONNECTED
        if stopped:
            raise RuntimeError("The user closed the SIMULATED Cody window")
        if visible_code:
            panel.configure(image="", text=visible_code, font=("Consolas", 46), foreground="#bffff0",
                            padx=56, pady=88)
            banner.configure(text="Cody Studio · SIMULATED · Pair this device in Codex")
        else:
            image, _ = device.frame()
            picture = ImageTk.PhotoImage(image)
            panel.configure(image=picture, text="", padx=0, pady=0)
            panel.image = picture
            banner.configure(text=f"SIMULATED · {snapshot.state.value} · {source_caption}")
        if snapshot.state == LinkState.TIMED_OUT and not retry.winfo_ismapped():
            retry.pack()
        elif snapshot.state != LinkState.TIMED_OUT and retry.winfo_ismapped():
            retry.pack_forget()
        window.update()
        event = snapshot.event_payload
        if target and snapshot.request_id == target and event and event.kind == EventKind.QUESTION:
            if event.origin_title != b["title"] or not event.choices or event.choices[0].choice_id != "return":
                raise RuntimeError("Question origin or semantic choice changed")
            encoded = encode_payload(event).encode("ascii")
            identity = target.encode("ascii")
            state = snapshot.event_state
            ttl = snapshot.event_remaining_seconds
        else:
            encoded, identity, state, ttl = b"", b"", "none", 0
        key = identity, state, encoded
        err = publish(online, identity, state.encode("ascii"), encoded, ttl, key != signature)
        if err:
            raise RuntimeError(f"Native event ingestion rejected the live observation ({err:#x})")
        if identity and (not seen or state != seen[-1]):
            seen.append(state)
        signature = key
        return snapshot

    # condition: Accept only a positive observation from the current loopback or retired native frame.
    # seconds, reason: Bounded deadline and actionable failure context.
    def wait(condition, seconds, reason):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            snapshot = pump()
            value = condition(snapshot)
            if value:
                return value
            time.sleep(0.07)
        raise TimeoutError(f"{reason}. Native frames: {directory}")

    def dwell(seconds):
        until = time.monotonic() + seconds
        wait(lambda _: time.monotonic() >= until, seconds + 3, "Render timeout")

    def shot(name, label):
        image = capture(name)
        frames.append((name, label))
        return image

    try:
        bind(send)
        bind_dismiss(dismiss)
        print(f"Studio SIMULATED window ready. Capture directory: {directory}. {source_caption}.", flush=True)
        navigate(not_now, "make-it-yours")
        navigate((233, 407), "companion-idle")
        sn = device.read_snapshot()
        sn["network"] = {"connected": True, "ssid": "CODY-STUDIO", "rssi": -48}
        device.apply_snapshot(sn)
        device.boot()
        dwell(1.1)
        tap((151, 236))
        current = wait(lambda _: v if (v := view()) and v[0] == 102 and a["id"] in v[4] and b["id"] in v[4] else None,
                       9, "Two selected source chats did not appear in the native picker")
        dwell(0.9)
        shot("01-chat-list", "1. Le due chat reali")
        tap((233, 196 + 60 * current[4].index(a["id"])))
        wait(lambda _: (v := view()) and v[0] == 108 and v[1] == a["id"] and v[4],
             8, "Cannot open the chosen chat's activity")
        dwell(0.75)
        shot("02-chat-open", "2. Apro la prima chat")
        tap((233, 371))
        before = wait(lambda _: v if (v := view()) and v[0] == 108 and v[2] == a["id"] and v[4] else None,
                      8, "The chosen chat was not followed")
        # Prefer a noninitial position when the genuine source has additional activity.
        swipe((330, 233), (130, 233))
        dwell(1)
        before = view()
        if not before or before[:3] != (108, a["id"], a["id"]) or not before[4]:
            raise AssertionError("The followed events were lost before the question")
        image_before = shot("03-following-events", "3. Seguo questa chat")
        snapshot, _ = endpoint.observe()
        if snapshot.state in (LinkState.UNPAIRED, LinkState.TIMED_OUT):
            endpoint.act("pair")
        if snapshot.state != LinkState.CONNECTED:
            print("WAITING_FOR_PAIRING: Use the code visible on Cody Studio SIMULATED.", flush=True)
        wait(lambda s: s.state == LinkState.CONNECTED, 300, "Pair Cody Studio using its visible code")
        control = directory / "demo-question.id"
        print(f"WAITING_FOR_QUESTION project=Cody origin={b['title']} id_file={control}", flush=True)
        def issued(_):
            if not control.exists():
                return False
            identity = control.read_text(encoding="ascii").strip()
            if len(identity) != 32 or any(c not in "0123456789abcdef" for c in identity):
                raise ValueError("Control file must contain only the expected question ID")
            return identity
        target = wait(issued, 300, "No question was issued from the selected originating chat")
        wait(lambda s: s.request_id == target and s.event_state == "pending" and view() is None,
             15, "The question did not enter the native foreground")
        dwell(0.27)
        shot("04-question-intro", "4. Domanda della seconda chat")
        dwell(1.28)
        shot("05-question-choices", "5. Le scelte")
        tap((233, 285))
        dwell(0.66)
        shot("06-review-choice", "6. Rileggo la scelta")
        tap((233, 388))
        wait(lambda _: sent, 4, "The native Send control did not admit the selected answer")
        dwell(0.24)
        shot("07-awaiting-confirmation", "7. In attesa di Codex")
        print("ANSWER_SENT_FROM_SIMULATOR: poll the original capability and acknowledge the answer.", flush=True)
        wait(lambda s: s.request_id == target and s.event_state == "delivered", 180,
             "The originating chat did not acknowledge the answer")
        dwell(0.28)
        shot("08-delivered", "8. Ricevuta da Codex")
        try:
            after = wait(lambda _: v if (v := view()) and v == before else None,
                         8, "The identical activity page, IDs and row positions were not restored")
        except TimeoutError:
            capture("debug-restore-timeout")
            print(f"Native return expected={before!r}, observed={view()!r}, transaction={seen!r}", flush=True)
            raise
        dwell(0.52)
        image_after = shot("09-returned-events", "9. Stessi eventi e posizione")
        region = (63, 167, 403, 346)
        if image_before.crop(region).tobytes() != image_after.crop(region).tobytes():
            raise AssertionError("Activity rows differ at their original pixel coordinates")
        if len(sent) != 1 or "delivered" not in seen:
            raise AssertionError("Expected one scoped answer and recipient acknowledgement")
        storyboard(frames, directory, observed_at)
        receipt = dict(schema="cody.simulated.live-chat-flow.v1", source="selected native Codex journals",
                       observations=[dict(title=x["title"], calls=x["calls"],
                                          at=datetime.fromtimestamp(x["observed"], timezone.utc).isoformat()) for x in chats],
                       before=before, after=after, identical_activity_pixels=True,
                       transport="authenticated SIMULATED loopback", answer_states=seen, recipient_acknowledged=True)
        (directory / "live-chat-flow.json").write_text(json.dumps(receipt, ensure_ascii=False, indent=2), encoding="utf8")
        print(f"Native chat selection, scoped recipient ACK and identical event rows verified: {directory}", flush=True)
    finally:
        bind(REPLY_CALLBACK())
        bind_dismiss(DISMISS_CALLBACK())
        window.destroy()
        endpoint.close()
