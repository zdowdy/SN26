from fastapi import FastAPI
from fastapi.responses import PlainTextResponse
from pydantic import BaseModel
from datetime import datetime, timezone

app = FastAPI()

# Temporary in-memory store. Phase 2 replaces this with SQLite so it
# survives a backend restart -- today it's just enough to prove the
# device's fresh-boot seq-resume flow end to end.
last_seq_by_device: dict[str, int] = {}


class EventIn(BaseModel):
    device_id: str
    seq: int
    sensor_type: str


@app.post("/event")
async def receive_event(event: EventIn):
    timestamp = datetime.now(timezone.utc).isoformat()
    last_seq_by_device[event.device_id] = max(
        last_seq_by_device.get(event.device_id, -1), event.seq
    )

    print(f"[{timestamp}] {event.device_id} seq={event.seq} type={event.sensor_type}")

    return {
        "status": "ok",
        "device_id": event.device_id,
        "seq": event.seq,
        "received_at": timestamp,
    }


@app.get("/devices/{device_id}/last_seq", response_class=PlainTextResponse)
async def get_last_seq(device_id: str):
    return str(last_seq_by_device.get(device_id, -1))
