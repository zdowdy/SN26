from fastapi import FastAPI, Request
from datetime import datetime, timezone

app = FastAPI()

@app.post("/event")
async def receive_event(request: Request):
    payload = await request.json()
    sensor_type = payload.get("sensor_type", "unknown")
    timestamp = datetime.now(timezone.utc).isoformat()

    print(f"[{timestamp}] Event received: {sensor_type}")

    return {"status": "ok", "sensor_type": sensor_type, "received_at": timestamp}