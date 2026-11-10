import streamlit as sl
from events import fetch_events, event_time, find_gaps, seconds_since_last_heard, format_age
from requests.exceptions import HTTPError, ConnectionError, Timeout

try:
    events=fetch_events()
except KeyError as e:
    sl.error("Error: SECURITY_NODE_URL not set")
    sl.stop()
except Timeout:
    sl.error("Error: Backend timed out")
    sl.stop()
except ConnectionError:
    sl.error("Error: Backend is unreachable")
    sl.stop()
except HTTPError as he:
    sl.error(f"Error: HTTPError return code {he.response.status_code} (404:wrong route/base URL | 500:bug in the backend | 401/403:backend wants authentication)")
    sl.stop()

sl.title("SECURITY_NODE")

if not events:
    sl.info("No events yet")
    sl.stop()

sl.header(events[0]["device_id"])

rows = [
    {
        "seq": event["seq"],
        "sensor_type": event["sensor_type"],
        "seq_valid": event["seq_valid"],
        "time": event_time(event),
    }
    for event in events
]

for gap in find_gaps(events):
    sl.warning(
        f"Up to {gap['missing']} event(s) may be missing between "
        f"seq {gap['after_seq']} and seq {gap['before_seq']}"
    )

sl.dataframe(rows)

sl.subheader("Status")
sl.caption(f"Last heard from the node {format_age(seconds_since_last_heard(events))} ago")
