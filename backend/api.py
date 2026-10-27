from datetime import datetime, timezone

from fastapi import BackgroundTasks, Depends, FastAPI
from fastapi.responses import PlainTextResponse
from sqlalchemy.exc import IntegrityError
from sqlmodel import Session, select

from .alerts import notify_motion_event
from .auth import verify_signature
from .database import create_db_and_tables, get_session
from .models import Event, EventBatchIn, EventIn

app = FastAPI()


@app.on_event("startup")
def on_startup() -> None:
    create_db_and_tables()


def _insert_event(
    event: EventIn, session: Session, background_tasks: BackgroundTasks
) -> Event:
    row = Event(**event.model_dump())
    session.add(row)
    try:
        session.commit()
    except IntegrityError:
        # Unique (device_id, seq) index rejected this row -- the device is
        # retrying an event we already stored. Fetch that row and answer as
        # if this were a fresh success; the device can't tell the difference.
        # No new notification: we already alerted for this event the first
        # time it was stored, and the device retrying doesn't change that.
        session.rollback()
        row = session.exec(
            select(Event).where(
                Event.device_id == event.device_id, Event.seq == event.seq
            )
        ).first()
    else:
        session.refresh(row)
        # seq_valid only says whether seq is usable for dedup -- not whether
        # this was a real intrusion. A PIR/reed event queued while the device
        # couldn't resume its seq still gets alerted on. Only an untrusted
        # boot event is device noise. Placeholder rows skip the unique index,
        # so a retried one can alert twice; two alerts beat zero.
        if row.seq_valid or row.sensor_type != "boot":
            background_tasks.add_task(
                notify_motion_event, row.device_id, row.sensor_type, row.timestamp
            )
    return row


def _event_response(row: Event) -> dict:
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


@app.post("/event", dependencies=[Depends(verify_signature)])
async def receive_event(
    event: EventIn,
    background_tasks: BackgroundTasks,
    session: Session = Depends(get_session),
):
    row = _insert_event(event, session, background_tasks)
    return _event_response(row)


@app.post("/events/batch", dependencies=[Depends(verify_signature)])
async def receive_events_batch(
    batch: EventBatchIn,
    background_tasks: BackgroundTasks,
    session: Session = Depends(get_session),
):
    # Each event goes through the same idempotent insert as a single POST,
    # so a device that delivers the same batch twice (e.g. it thought the
    # first attempt failed) can't create duplicate rows or duplicate alerts.
    results = [
        _event_response(_insert_event(event, session, background_tasks))
        for event in batch.events
    ]
    return {
        "status": "ok",
        "received": len(results),
        "backlog_depth": batch.backlog_depth,
        "results": results,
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
