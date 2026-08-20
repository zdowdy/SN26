from datetime import datetime, timezone
from typing import Optional

from sqlalchemy import Index, text
from sqlmodel import Field, SQLModel


class EventIn(SQLModel):
    device_id: str
    seq: int
    seq_valid: bool = True  # False if the device had no trustworthy resume point; don't use seq for dedup/ordering
    sensor_type: str
    timestamp: Optional[int] = None  # device's own clock, Unix epoch seconds; None if unsynced


class EventBatchIn(SQLModel):
    # How many events were sitting in the device's NVS queue when this
    # batch was sent -- a property of the device's backlog, not of any one
    # event, so it's reported once per batch rather than per event.
    backlog_depth: int
    events: list[EventIn]


class Event(EventIn, table=True):
    __tablename__ = "events"

    id: Optional[int] = Field(default=None, primary_key=True)
    received_at: datetime = Field(default_factory=lambda: datetime.now(timezone.utc))

    # seq is only a trustworthy dedup key when seq_valid is true (see above),
    # so the uniqueness rule only covers rows where it's true.
    __table_args__ = (
        Index(
            "ux_device_seq_when_valid",
            "device_id",
            "seq",
            unique=True,
            sqlite_where=text("seq_valid = 1"),
        ),
    )


class DeviceNotifyState(SQLModel, table=True):
    __tablename__ = "device_notify_state"

    # Cooldown is tracked per sensor_type, not just per device, so a PIR
    # trigger's cooldown doesn't suppress a REED trigger seconds later.
    device_id: str = Field(primary_key=True)
    sensor_type: str = Field(primary_key=True)
    last_notified_at: datetime
