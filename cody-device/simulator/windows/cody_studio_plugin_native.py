"""Read-only real PC observations rendered by firmware presenters in the native simulator."""

import ctypes as C
import re

from cody_native_rgb565 import LOGICAL_PIXEL_COUNT, native_rgb565_to_image
from cody_native_runtime import load_runtime_library
from ccp_tool_labels import TOOL_DISPLAY_KINDS

PAGES = ("W02", "W04", "W03", "W05", "C07", "C05", "C08")
COMPACTION_STATES = ("none", "active", "refreshed", "orphaned", "interrupted", "stale")
THUMBNAIL_PIXELS = 56 * 56
_NUMBERS = ("weekly_remaining_bps", "weekly_reset_epoch", "weekly_age_ms", "short_remaining_bps",
            "short_reset_epoch", "short_minutes", "short_age_ms", "today_tokens", "today_utc_day",
            "account_age_ms", "context_used", "context_capacity", "cumulative_tokens", "usage_age_ms",
            "activity_age_ms", "utc_epoch", "utc_offset_minutes", "compaction_age_ms", "turn_elapsed_ms")
_TEXT = {"chat_id": 65, "turn_id": 65, "chat_title": 256, "model": 129, "phase": 24, "action": 193}


class _Observation(C.Structure):
    _fields_ = [("abi", C.c_uint32)] + [(name, C.c_int32) for name in
        ("page", "connected", "available", "call_count", "compaction_state")
        ] + [(name, C.c_int64) for name in _NUMBERS] + [("compaction_sequence", C.c_uint64)] + [
        (name, C.c_char * size) for name, size in _TEXT.items()] + [
        ("calls", (C.c_char * 129) * 3), ("call_kinds", C.c_uint8 * 3),
        ("image_total", C.c_uint16), ("thumbnail_count", C.c_uint8), ("thumbnails", C.POINTER(C.c_uint16))]


# text: Actual source display text; empty is explicitly unavailable.
# size: Capacity including the C terminator.
# Returns a bounded printable caption for the native ASCII display.
def _caption(text, size):
    if not isinstance(text, str):
        raise ValueError("Expected a string in the PC observation")
    return bytes(ord(c) if " " <= c <= "~" else ord("?") for c in text[:size - 1])


# device: Optional already-loaded NativeDevice. None loads just its native presenter library.
# page_id: One of the isolated live Codex pages.
# observation: Current broker or local-session result, with null for each unavailable field.
# image_batch: Optional count and list of three or fewer 56x56 RGB565 frames for synthetic C08 only.
# Returns an independent firmware-rendered 466 by 466 RGB image; native errors propagate.
def render_live_page(device, page_id, observation, *, image_batch=None):
    if page_id not in PAGES or not isinstance(observation, dict):
        raise ValueError("Unknown PC observation or native Codex page")
    if type(observation.get("connected")) is not bool or type(observation.get("available")) is not bool:
        raise ValueError("The PC source must explicitly declare availability and plugin connection")
    sample = _Observation()
    sample.abi, sample.page = 2, PAGES.index(page_id)
    sample.available, sample.connected = observation["available"], observation["connected"]
    for name in _NUMBERS:
        value = observation.get(name)
        if value is not None and (type(value) is not int or value >= 2**63 or
                value < (-840 if name == "utc_offset_minutes" else 0)):
            raise ValueError(f"Invalid observed {name}")
        setattr(sample, name, value if value is not None else (-32768 if name == "utc_offset_minutes" else -1))
    compact = observation.get("compaction")
    sequence = observation.get("compaction_sequence")
    if compact is not None and compact not in COMPACTION_STATES:
        raise ValueError("Invalid observed compaction state")
    if sequence is not None and (type(sequence) is not int or not 0 <= sequence < 2**64):
        raise ValueError("Invalid observed compaction sequence")
    if compact not in (None, "none") and not sequence:
        raise ValueError("Active or completed compaction requires its sequence")
    sample.compaction_state = -1 if compact is None else COMPACTION_STATES.index(compact)
    sample.compaction_sequence = sequence or 0
    for name, size in _TEXT.items():
        value = observation.get(name) or ""
        if name in ("chat_id", "turn_id") and value and not re.fullmatch("[0-9a-f]{64}", value):
            raise ValueError(f"Invalid source {name}")
        setattr(sample, name, _caption(value, size))
    tools = observation.get("active_tools")
    if tools is not None and (not isinstance(tools, list) or len(tools) > 256 or
            any(not isinstance(label, str) or not label.strip() for label in tools)):
        raise ValueError("Invalid observed tool list")
    sample.call_count = len(tools) if tools is not None else -1
    kinds = observation.get("active_tool_kinds")
    if kinds is not None and (not isinstance(kinds, list) or tools is None or len(kinds) != len(tools) or
            any(kind not in TOOL_DISPLAY_KINDS for kind in kinds)):
        raise ValueError("Invalid observed tool provider list")
    for i, label in enumerate((tools or [])[:3]):
        sample.calls[i].value = _caption(label, 129)
        sample.call_kinds[i] = TOOL_DISPLAY_KINDS.index(kinds[i]) if kinds is not None else 0
    if image_batch is not None:
        if page_id != "C08" or observation.get("source") != "synthetic":
            raise ValueError("Image batches require the explicit Cody now synthetic source")
        total, thumbnails = image_batch
        if (type(total) is not int or not 1 <= total <= 65535 or not isinstance(thumbnails, (list, tuple)) or
                len(thumbnails) > min(total, 3) or
                any(type(bitmap) is not bytes or len(bitmap) != 2 * THUMBNAIL_PIXELS for bitmap in thumbnails)):
            raise ValueError("Invalid synthetic image batch")
        sample.image_total, sample.thumbnail_count = total, len(thumbnails)
        if thumbnails:
            bitmap_buffer = (C.c_uint16 * (len(thumbnails) * THUMBNAIL_PIXELS)).from_buffer_copy(b"".join(thumbnails))
            sample.thumbnails = bitmap_buffer
    api = device.api if device is not None else load_runtime_library("graphics-device")
    draw = api.cody_host_plugin_frame
    draw.argtypes = [C.POINTER(_Observation), C.c_size_t, C.POINTER(C.c_uint16), C.c_size_t]
    draw.restype = C.c_int32
    pixels = (C.c_uint16 * LOGICAL_PIXEL_COUNT)()
    err = draw(C.byref(sample), C.sizeof(sample), pixels, LOGICAL_PIXEL_COUNT)
    if err:
        raise RuntimeError(f"Native Codex page {page_id} could not be prepared (0x{err:x})")
    return native_rgb565_to_image(pixels)
