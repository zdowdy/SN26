from fastapi import FastAPI
from fastapi.responses import PlainTextResponse
from pydantic import BaseModel
from datetime import datetime, timezone
from typing import Optional

app = FastAPI()

# Temporary in-memory store. Phase 2 replaces this with SQLite so it
# survives a backend restart -- today it's just enough to prove the
# device's fresh-boot seq-resume flow end to end.
last_seq_by_device: dict[str, int] = {}


class EventIn(BaseModel):
    device_id: str
    seq: int
    sensor_type: str
    timestamp: Optional[int] = None  # device's own clock, Unix epoch seconds; None if unsynced


@app.post("/event")
async def receive_event(event: EventIn):
    received_at = datetime.now(timezone.utc).isoformat()
    device_time = (
        datetime.fromtimestamp(event.timestamp, tz=timezone.utc).isoformat()
        if event.timestamp is not None
        else None
    )
    last_seq_by_device[event.device_id] = max(
        last_seq_by_device.get(event.device_id, -1), event.seq
    )

    print(f"[{received_at}] {event.device_id} seq={event.seq} type={event.sensor_type} "
          f"device_time={device_time}")

    return {
        "status": "ok",
        "device_id": event.device_id,
        "seq": event.seq,
        "device_time": device_time,
        "received_at": received_at,
    }


@app.get("/devices/{device_id}/last_seq", response_class=PlainTextResponse)
async def get_last_seq(device_id: str):
    return str(last_seq_by_device.get(device_id, -1))
