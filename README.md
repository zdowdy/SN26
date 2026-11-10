# Security Node

A battery-powered ESP32 door and motion sensor. It sleeps until a PIR sensor or a magnetic reed switch trips, then sends signed events to a FastAPI backend, which pushes a Telegram alert to your phone. It is built to keep working through power, WiFi and server outages: every event is saved to flash before the radio turns on and delivered later without losing events or repeating alerts for retries.

## Highlights

- **Never loses or double-counts an event.** Each event is written to flash before the radio turns on, then delivered at least once and deduplicated on the backend. After a power loss the node recovers its sequence counter from the backend and from its own queue, so a real event is never mistaken for a duplicate and dropped. Verified with the router off: 6 wakes queued, all delivered in one batch afterward.
- **63% shorter wake.** A static IP skips DHCP, cutting a sensor wake from about 3.6 s to about 1.3 s (5 wakes each, bench measurement).
- **Signed requests.** Every batch is signed with HMAC-SHA256 using a secret shared by the node and the backend. The secret never crosses the network. Unsigned requests are rejected with 401, and signed ones from the node return 200.

## How it works

The node spends nearly all its time in deep sleep. Each wake is one pass from reset to sleep. There is no main loop.

1. **Wake.** The PIR (GPIO 27) or the reed switch (GPIO 26) raises a pin. The node reads the reset reason first, then the wake-pin status, to tell a sensor event from a power-on or a timer recheck.
2. **Timestamp.** It reads the time from a DS3231 real-time clock, which keeps time through power loss.
3. **Queue.** It writes the event (device ID, sequence number, sensor, timestamp, and whether the sequence number is trusted) to a ring buffer in flash. The radio is still off, so the event survives a power cut from this point on.
4. **Connect.** It connects to WiFi with a static IP and a cached access-point channel and BSSID, which skips DHCP and the scan. If that fails, it falls back to a full scan.
5. **Resume the counter (when needed).** After a power-on, or if the counter fails its CRC check, the node asks the backend for the highest sequence number it has stored and resumes past it and past anything still queued. It tries this up to 3 times, 500 ms apart.
6. **Send.** It signs the JSON batch with HMAC-SHA256 and POSTs it to `/events/batch` with the signature in an `X-Signature` header.
7. **Verify and store.** The backend checks the signature against the raw body, then inserts each event. A unique `(device_id, seq)` index turns a retried event into a harmless duplicate: no new row and no new alert.
8. **Alert.** For a new event the backend sends a Telegram message, subject to a per-device, per-sensor cooldown.
9. **Clear and sleep.** The node clears events from its queue only after a 2xx response, waits for the sensor pin to drop, and goes back to deep sleep. If anything failed, the events wait for the next wake.

## Reliability

A security node has one job it can't get wrong: if something happened, the owner finds out. These are the design decisions that protect that guarantee.

### Save first, send second

The node writes each event to a ring buffer in flash before it turns the WiFi radio on. WiFi is the stage most likely to fail or stall, and a power cut during a wake would otherwise erase an intrusion the node had already detected. With this ordering, a router outage, a dead backend or a power loss still leaves the event queued. The node clears an event only after the backend answers with a 2xx, so the worst case is a late alert, not a missing one. The queue holds 8 events and, when full, drops the oldest so the newest is always recorded.

### Sequence numbers, and when to trust them

Each event carries a sequence number so the backend can tell a retry from something new. The counter lives in RTC memory, which survives deep sleep but not a power cut, so the node protects it with a CRC32 and keeps a `trusted` flag in the same checksummed struct. A counter is trusted only if its checksum matches and it was last confirmed against the backend.

When the counter can't be trusted, the node asks the backend for the highest seq it has stored, then resumes from the larger of that number and one past anything still waiting in its own queue. That second part matters. The backend only knows about events it has received. If the node reused a seq still sitting in its queue, the backend's unique `(device_id, seq)` index would see a duplicate and silently ignore a real event, which means a lost alert.

### When the node can't resume

If the node can't reach the backend to resume, it still queues and sends the event, marked `seq_valid = false` with a placeholder seq. The backend stores it without dedup and still alerts on it, because a mislabeled alert beats a missing one. The only exception is a reboot event with an untrusted seq, which is treated as device noise. A retried placeholder can alert twice, because it skips the unique index.

### Safe to retry

The backend inserts each event idempotently. If a retry hits the unique index, it returns the existing row as a success, with no new row and no new alert. This is what lets the node resend after a lost reply without creating duplicates.

### Verified

With the router off, 6 sensor wakes queued, and all 6 were delivered in order in one batch once it came back.

## Security

Every batch the node sends gets signed with HMAC-SHA256, which is similar to a fingerprint of that batch that can only be made if you know the "secret". It prevents any attackers on my network from forging events and tampering with the body of the events. If the signature is missing or wrong, the backend rejects the request with a 401 and stores nothing.

- **Forging:** without the secret, an attacker can't make a request the backend will accept. A fake event is worse than a false alarm. If an attacker sends an event with the seq number my node is about to use, the backend would treat my real event as a duplicate and silently drop it.
- **Tampering:** if someone catches a real batch and changes even one byte, like turning `door` into `motion`, the fingerprint no longer matches and the backend rejects it.

The "secret" is the key to the HMAC, and it is never sent over the network to prevent an attacker from gaining access to it. It is held in two different locations: one is in the flash of the device and the other comes from the backend's OS environment. On the node it's stored in `sdkconfig`, which is gitignored and has never been committed. If the secret is left empty, the node refuses to send and the events stay queued until it's set. To set the secret, see [Hardware and setup](#hardware-and-setup).

In the current version there are limitations to what the HMAC can protect. Two of the most notable: it is unable to protect an event from being blocked from reaching the backend, and the events are sent as plain text, so anyone on the network can read them and see when I'm home. I do plan on adding TLS (Transport Layer Security) on top of the HMAC to encrypt the events being sent to the backend. See [Limitations and future work](#limitations-and-future-work).

## Power

The battery life right now is about 1 day, not the months I was aiming for. The firmware isn't the problem. The battery shield is.

### What I measured

I put my multimeter in series with the battery and measured the node while it was asleep. The whole system was pulling about 129 mA, when a sleeping ESP32 should be using a few mA at most. To find where it was going, I took the system apart one piece at a time. The shield by itself, with nothing connected and in HOLD mode (which keeps the output on all the time), pulled about 124 mA. That means the ESP32 side was only using about 5-6 mA, so the ESP32 was sleeping like it should.

Without HOLD, the shield draws about 10.5 mA, then shuts itself off after about 40 seconds. That means HOLD mode alone costs about 113 mA. The shield is built around an SW6008 power bank chip, which turns its output off when the load gets small. A sleeping ESP32 is a small load, so HOLD mode is the only way to keep this shield powering the node.

### Why the static IP doesn't help battery life

The static IP cut each wake from about 3.6 s to about 1.3 s. Assuming the radio draws about 200 mA while it's on (not measured, because WiFi peaks go past my meter's 250 mA fuse), that saves about 0.12 mAh per wake. One hour of sleep at 129 mA uses 129 mAh. The node would need about 1,000 wakes to save as much as it spends in one hour asleep. When the node sleeps almost all the time, the sleep current decides the battery life.

### The fix

A 3000 mAh 18650 at 129 mA lasts about 23 hours. Getting to 90 days would need an average of about 1.39 mA. The fix is a different power path: either a different shield with a low quiescent current and no low-load shutoff, or a custom PCB with a low-power regulator wired straight to the battery. I chose to keep the current shield for now and finish the rest of the project first.

## Hardware and setup

### Parts

- ESP32-DevKitC 32E
- HC-SR501 PIR motion sensor
- Door reed switch with magnet
- DS3231 real-time clock module with a CR2032 backup battery (keeps the time when the main battery is out)
- 3000 mAh 18650 battery
- 18650 battery shield ("5V 3A / 3V 1A output", SW6008 chip, with a HOLD button)
- Breadboard and jumper wires

### Wiring

The shield's 5V output powers everything. The PIR needs 5V, and the ESP32's onboard regulator turns 5V into 3.3V for the other parts. The shield's 3V output is unused.

| From | To |
|---|---|
| Shield 5V | 5V rail |
| 5V rail | HC-SR501 VCC, DevKitC 5V pin |
| DevKitC 3V3 pin | 3.3V rail |
| 3.3V rail | DS3231 VCC, reed switch lead 1 |
| Reed switch lead 2 | GPIO 26 |
| HC-SR501 OUT | GPIO 27 |
| DS3231 SDA | GPIO 21 |
| DS3231 SCL | GPIO 22 |
| All GND pins | GND rail |

The HC-SR501 runs on 5V, but its OUT pin only goes up to 3.3V, so it's safe to wire straight to the ESP32. The reed switch doesn't need a resistor: the firmware turns on the ESP32's internal pull-down on GPIO 26, so the pin reads LOW until the switch closes and connects it to 3.3V.

Put the shield in HOLD mode, or it will shut off when the ESP32 goes to sleep (see [Power](#power)).

### Firmware

The firmware is built with ESP-IDF 6.0.2.

1. Run `idf.py menuconfig` and go to **Security Node WiFi Configuration**. Set:
   - **WiFi SSID** and **WiFi Password**
   - **Backend base URL**: the IP and port of the PC running the backend, e.g. `http://192.168.1.4:8000`
   - **Shared HMAC secret**: any long random string. The backend needs the same value.
   - **Use a static IP instead of DHCP** (optional): makes each wake much shorter. Reserve the address in your router first so nothing else gets it.
2. Save and exit. The settings are written to `sdkconfig`, which is gitignored, so your WiFi password and secret stay out of git.
3. Run `idf.py -p <PORT> build flash monitor`. If it can't connect, hold BOOT, tap EN, and keep holding BOOT until flashing starts.

You don't need to set the clock. On first boot the node gets the time over the internet (SNTP) and writes it to the DS3231.

### Backend

The backend is a FastAPI server that stores events in SQLite and sends Telegram alerts. Use a different terminal from the one you build the firmware in, so the Python environment and ESP-IDF don't get mixed up.

1. Make a Telegram bot: message **@BotFather** on Telegram, send `/newbot`, and copy the token it gives you.
2. Get your chat ID: send your new bot any message, then open `https://api.telegram.org/bot<TOKEN>/getUpdates` in a browser. The number in `"chat":{"id":...}` is your chat ID.
3. From the repo root, create a virtual environment and install the dependencies (`fastapi`, `uvicorn`, `sqlmodel`, `httpx`):
   ```powershell
   python -m venv backend-env
   .\backend-env\Scripts\Activate.ps1
   pip install -r backend/requirements.txt
   ```
4. Set the environment variables in the same terminal you'll run the server from. `NODE_HMAC_SECRET` must match the **Shared HMAC secret** you set in menuconfig exactly, or every request from the node gets rejected with 401.
   ```powershell
   $env:NODE_HMAC_SECRET = "<same secret as menuconfig>"
   $env:TELEGRAM_BOT_TOKEN = "<token from BotFather>"
   $env:TELEGRAM_CHAT_ID = "<your chat ID>"
   # optional, default 60
   $env:NOTIFY_COOLDOWN_SECONDS = "60"
   ```
5. From the repo root, start the server:
   ```powershell
   uvicorn backend.api:app --host 0.0.0.0 --port 8000
   ```

The database file `security_node.db` is created in whatever folder you start the server from, so always start it from the repo root. If the node can't reach the backend, check that Windows Firewall isn't blocking port 8000.

### Dashboard

A web page that shows what the node has been doing, so you don't have to read the database or wait for a Telegram message. It reads the backend's `GET /events` and shows three things:

- **Event table.** One row per event, newest first: the sequence number, which sensor fired, whether the sequence number can be trusted, and the time. The time is the one from the node's clock. If the node sent no time at all (its clock wasn't set), the page uses the time the backend received the event instead. A time that is there but wrong is shown as sent.

- **Missing-event warning.** Sequence numbers count up by one, so a jump means events went missing, for example when the node's queue filled up during a long WiFi outage. The page says "up to N events may be missing" because it can't be sure. Events marked untrusted are left out of this check.
- **Last heard.** "Last heard from the node 5 minutes ago", based on when the backend last received anything.

To run it, with the backend already running:

1. From the repo root, make a virtual environment and install the dashboard's packages (`streamlit` and `requests`):
   ```powershell
   python -m venv .venv
   .\.venv\Scripts\Activate.ps1
   pip install -r dashboard/requirements.txt
   ```
2. Tell the dashboard where the backend is. Use `127.0.0.1` if it's on the same computer, or that computer's address if it isn't. Don't put a `/` at the end:
   ```powershell
   $env:SECURITY_NODE_URL = "http://127.0.0.1:8000"
   ```
3. Start the dashboard and open the address it prints (usually `http://localhost:8501`):
   ```powershell
   streamlit run dashboard/app.py
   ```

If the backend is off, too slow, or the address is wrong, the page shows an error message instead of the table.

It only knows what the backend has received. If the node goes quiet, the page can't tell you whether it's broken or whether nothing happened, because the node doesn't check in on a schedule (see [Limitations](#limitations-and-future-work)). It also doesn't refresh itself, so reload the page to see new events. And like the other GET routes, anyone on the network who can reach the page can read your event history.

The dashboard has tests for the missing-event check, the time handling, the status line and each error message. They don't need the backend or a browser. From the repo root, with the dashboard's packages installed, run `python -m unittest discover -s tests`.

## Limitations and future work

This is a working prototype, not a finished product. These are the gaps I know about and how I'd fix them.

### Security

- **No encryption.** Events are sent as plain text over HTTP, so anyone on the network can read them and see when I'm home. **Fix:** add TLS (HTTPS) on top of the HMAC. TLS proves the server is real and hides the data, but it doesn't prove who the node is, so the HMAC stays.
- **The GET routes aren't signed.** `GET /events` returns the whole event history, and `GET /devices/{id}/last_seq` returns the last seq. Anyone on the network can call them at any time. That's easier than sniffing, because one request gives months of history. **Fix:** require a signature on the GET routes too.
- **A stolen node leaks the secret.** The secret is compiled into the firmware, so anyone who dumps the flash can sign fake events. Every node uses the same secret, so one stolen node could fake events for all of them. **Fix:** a different secret for each device, so a stolen node can only fake its own events.
- **Blocked events go unnoticed.** Signing can't stop someone from blocking the node's requests, and the backend has no way to know a wake happened. A blocked batch is still accepted if it's sent later. **Fix:** a heartbeat. The node checks in on a schedule, and the backend alerts when a check-in doesn't arrive.

### Reliability

- **Placeholder events can alert twice.** When the node can't resume its counter, it sends events with `seq_valid = false`. Those skip the dedup index, so a retry or a replay sends a second alert. **Fix:** dedup placeholders on device, sensor and timestamp, but only when the timestamp is valid. Without a valid timestamp, two different real events could look the same, and dropping a real event is worse than an extra alert.
- **The queue holds 8 events.** If the WiFi is down long enough for more than 8 events to happen, the oldest ones are dropped. **Fix:** a bigger queue in flash.

### Power and hardware

- **The battery lasts about a day.** The shield draws about 124 mA in HOLD mode (see [Power](#power)). **Fix:** a different shield with a low quiescent current, or a custom PCB.
- **It's on a breadboard.** Wires and parts are exposed, so it isn't ready to mount on a door. **Fix:** a custom PCB with a low-power regulator wired straight to the battery. That fixes the power problem too.
