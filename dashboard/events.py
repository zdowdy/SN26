import requests
import os
from datetime import datetime, timezone

def fetch_events():

    base_url=os.environ["SECURITY_NODE_URL"]
    response=requests.get(base_url+'/events',timeout=5)
    response.raise_for_status()

    return response.json()


def find_gaps(events):
    """Find jumps in seq (lost events). Skips seq_valid=False rows (placeholder seq).
    Sorts by seq, not database id; missing = next - prev - 1."""

    valid_seqs = []
    for event in events:
        if event["seq_valid"]:
            valid_seqs.append(event["seq"])

    valid_seqs.sort()

    gaps = []
    for i in range(1, len(valid_seqs)):
        prev_seq = valid_seqs[i - 1]
        this_seq = valid_seqs[i]
        missing = this_seq - prev_seq - 1
        if missing > 0:
            gaps.append(
                {
                    "after_seq": prev_seq,
                    "before_seq": this_seq,
                    "missing": missing,
                }
            )
    return gaps


def event_time(event):
    """Device time as a UTC datetime, or received_at if the device clock was invalid.
    Both are converted to one type so the table column isn't mixed."""
    if event["timestamp"] is not None:
        return datetime.fromtimestamp(event["timestamp"], tz=timezone.utc)
    return received_time(event)


def received_time(event):
    """Return when the backend received the event, as a UTC datetime."""
    received = datetime.fromisoformat(event["received_at"])
    # SQLite drops the timezone, so received_at can arrive without one. It is UTC.
    if received.tzinfo is None:
        received = received.replace(tzinfo=timezone.utc)
    return received


def seconds_since_last_heard(events):
    """Seconds since the backend last heard from the node, by received_at (the device
    clock can be wrong). events[0] is newest: the API sorts by id, set at insert."""
    newest = received_time(events[0])
    seconds = (datetime.now(timezone.utc) - newest).total_seconds()
    # Clocks on the two machines can differ slightly; never show a negative age.
    return max(seconds, 0)


def format_age(seconds):
    """Turn a number of seconds into text like '45 seconds' or '3 hours'."""
    seconds = int(seconds)
    if seconds < 60:
        return f"{seconds} second(s)"
    minutes = seconds // 60
    if minutes < 60:
        return f"{minutes} minute(s)"
    hours = minutes // 60
    if hours < 48:
        return f"{hours} hour(s)"
    return f"{hours // 24} day(s)"