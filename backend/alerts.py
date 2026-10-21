import logging
import os
from datetime import datetime, timezone
from typing import Optional

import httpx
from sqlmodel import Session

from .database import engine
from .models import DeviceNotifyState

logger = logging.getLogger(__name__)

NOTIFY_COOLDOWN_SECONDS = int(os.environ.get("NOTIFY_COOLDOWN_SECONDS", "60"))
TELEGRAM_BOT_TOKEN = os.environ.get("TELEGRAM_BOT_TOKEN")
TELEGRAM_CHAT_ID = os.environ.get("TELEGRAM_CHAT_ID")


def _send_telegram_message(text: str) -> None:
    if not TELEGRAM_BOT_TOKEN or not TELEGRAM_CHAT_ID:
        # A missing env var used to drop every alert silently -- say so.
        logger.warning(
            "Telegram alert NOT sent (TELEGRAM_BOT_TOKEN/TELEGRAM_CHAT_ID unset): %s",
            text,
        )
        return
    url = f"https://api.telegram.org/bot{TELEGRAM_BOT_TOKEN}/sendMessage"
    try:
        httpx.post(url, json={"chat_id": TELEGRAM_CHAT_ID, "text": text}, timeout=10)
    except httpx.HTTPError:
        pass


def notify_motion_event(
    device_id: str, sensor_type: str, timestamp: Optional[int]
) -> None:
    now = datetime.now(timezone.utc)

    when = (
        datetime.fromtimestamp(timestamp, tz=timezone.utc).isoformat()
        if timestamp is not None
        else "unknown time"
    )

    if sensor_type == "boot":
        # A restart isn't an intrusion, but an unexplained one can be a tamper
        # signal (power cut), so it still alerts -- worded as a restart, and
        # with no cooldown, since a healthy node restarts rarely.
        _send_telegram_message(
            f"Node {device_id} restarted (power loss or reset) at {when}"
        )
        return

    with Session(engine) as session:
        state = session.get(DeviceNotifyState, (device_id, sensor_type))
        if state is not None:
            # SQLite has no native datetime type -- SQLAlchemy round-trips a
            # tz-aware value through it as naive UTC text, so it has to be
            # re-attached here before it can be compared against `now`.
            last_notified_at = state.last_notified_at.replace(tzinfo=timezone.utc)
            elapsed = (now - last_notified_at).total_seconds()
            if elapsed < NOTIFY_COOLDOWN_SECONDS:
                return
            state.last_notified_at = now
        else:
            state = DeviceNotifyState(
                device_id=device_id, sensor_type=sensor_type, last_notified_at=now
            )
        session.add(state)
        session.commit()

    _send_telegram_message(f"{sensor_type} detected on {device_id} at {when}")
