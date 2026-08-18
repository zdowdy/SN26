from datetime import datetime, timezone

from fastapi import Depends, FastAPI
from fastapi.responses import PlainTextResponse
from sqlalchemy.exc import IntegrityError
from sqlmodel import Session, select

from .database import create_db_and_tables, get_session
from .models import Event, EventIn

app = FastAPI()


@app.on_event("startup")
def on_startup() -> None:
    create_db_and_tables()


@app.post("/event")
async def receive_event(event: EventIn, session: Session = Depends(get_session)):
    row = Event(**event.model_dump())
    session.add(row)
    try:
        session.commit()
    except IntegrityError:
        # Unique (device_id, seq) index rejected this row -- the device is
        # retrying an event we already stored. Fetch that row and answer as
        # if this were a fresh success; the device can't tell the difference.
        session.rollback()
        row = session.exec(
            select(Event).where(
                Event.device_id == event.device_id, Event.seq == event.seq
            )
        ).first()
    else:
        session.refresh(row)

    device_time = (
        datetime.fromtimestamp(row.timestamp, tz=timezone.utc).isoformat()
        if row.timestamp is not None
        else None
    )
    return {
        "status": "ok",
        "device_id": row.device_id,
        "seq": row.seq,
        "device_time": device_time,
        "received_at": row.received_at.isoformat(),
    }


@app.get("/events", response_model=list[Event])
async def list_events(
    skip: int = 0, limit: int = 100, session: Session = Depends(get_session)
):
    limit = min(limit, 500)
    return session.exec(
        select(Event).order_by(Event.id.desc()).offset(skip).limit(limit)
    ).all()


@app.get("/devices/{device_id}/last_seq", response_class=PlainTextResponse)
async def get_last_seq(device_id: str, session: Session = Depends(get_session)):
    last_seq = session.exec(
        select(Event.seq)
        .where(Event.device_id == device_id, Event.seq_valid.is_(True))
        .order_by(Event.seq.desc())
    ).first()
    return str(last_seq if last_seq is not None else -1)
