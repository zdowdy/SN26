import requests
import os
from datetime import datetime, timezone

def fetch_events():

    base_url=os.environ["SECURITY_NODE_URL"]
    response=requests.get(base_url+'/events',timeout=5)
    response.raise_for_status()

    return response.json()


def find_gaps(events):
    """Return a list of suspected runs of lost events, one dict per run.

    Rows with seq_valid=False carry a placeholder seq (0), so they are left
    out. The rest are sorted by seq (not by the database id, which is only
    the order the backend stored them), and each consecutive pair is checked:
    missing = next - prev - 1.
    """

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
    """Return one comparable, timezone-aware UTC datetime for an event.

    The device's timestamp is a Unix-epoch integer (None if its clock was
    invalid); received_at is an ISO string from the backend. Both are
    converted to the same type so the table column isn't a mix of
    integers and strings.
    """
    if event["timestamp"] is not None:
        return datetime.fromtimestamp(event["timestamp"], tz=timezone.utc)
    return received_time(event)


def received_time(event):
    """Return when the backend received the event, as a UTC datetime."""
    received = datetime.fromisoformat(event["received_at"])
    # SQLite doesn't keep timezone info, so received_at can arrive without an
    # offset even though the backend stored it in UTC. Treat naive as UTC.
    if received.tzinfo is None:
        received = received.replace(tzinfo=timezone.utc)
    return received


def seconds_since_last_heard(events):
    """Seconds since the backend last received anything from the node.

    Uses received_at (the backend's clock), not the device timestamp, because
    the device clock can be wrong and a queued event can be hours old when it
    finally arrives. events[0] is the newest: the API sorts by database id,
    and received_at is assigned when the row is inserted, so the highest id
    has the latest received_at.
    """
    newest = received_time(events[0])
    seconds = (datetime.now(timezone.utc) - newest).total_seconds()
    # Never show a negative age if the two machines' clocks disagree slightly.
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