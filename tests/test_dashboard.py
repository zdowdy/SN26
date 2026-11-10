"""Tests for the dashboard. Run from the repo root: python -m unittest discover tests"""
import os
import sys
import unittest
from datetime import datetime, timedelta, timezone
from unittest import mock

import requests

DASHBOARD_DIR = os.path.join(os.path.dirname(__file__), "..", "dashboard")
sys.path.insert(0, DASHBOARD_DIR)

import events  # noqa: E402


def ev(seq, valid=True):
    return {"seq": seq, "seq_valid": valid}


class FindGapsTest(unittest.TestCase):
    def test_jump_reports_missing_count(self):
        gaps = events.find_gaps([ev(4), ev(5), ev(13)])
        self.assertEqual(gaps, [{"after_seq": 5, "before_seq": 13, "missing": 7}])

    def test_consecutive_has_no_gaps(self):
        self.assertEqual(events.find_gaps([ev(1), ev(2), ev(3)]), [])

    def test_order_does_not_matter(self):
        self.assertEqual(len(events.find_gaps([ev(13), ev(4), ev(5)])), 1)

    def test_invalid_rows_are_ignored(self):
        gaps = events.find_gaps([ev(13), ev(0, False), ev(5), ev(4)])
        self.assertEqual(gaps, [{"after_seq": 5, "before_seq": 13, "missing": 7}])

    def test_empty_and_single(self):
        self.assertEqual(events.find_gaps([]), [])
        self.assertEqual(events.find_gaps([ev(7)]), [])


class EventTimeTest(unittest.TestCase):
    def test_device_timestamp_wins(self):
        e = {"timestamp": 1730592000, "received_at": "2026-11-09T14:03:22"}
        self.assertEqual(
            events.event_time(e), datetime(2024, 11, 3, tzinfo=timezone.utc)
        )

    def test_falls_back_to_received_at_without_timezone(self):
        e = {"timestamp": None, "received_at": "2026-11-09T14:03:22"}
        self.assertEqual(
            events.event_time(e), datetime(2026, 11, 9, 14, 3, 22, tzinfo=timezone.utc)
        )

    def test_falls_back_to_received_at_with_timezone(self):
        e = {"timestamp": None, "received_at": "2026-11-09T14:03:22+00:00"}
        self.assertEqual(
            events.event_time(e), datetime(2026, 11, 9, 14, 3, 22, tzinfo=timezone.utc)
        )


class StatusLineTest(unittest.TestCase):
    def test_format_age(self):
        self.assertEqual(events.format_age(30), "30 second(s)")
        self.assertEqual(events.format_age(300), "5 minute(s)")
        self.assertEqual(events.format_age(3 * 3600), "3 hour(s)")
        self.assertEqual(events.format_age(4 * 86400), "4 day(s)")

    def test_seconds_since_last_heard(self):
        past = datetime.now(timezone.utc) - timedelta(minutes=2)
        age = events.seconds_since_last_heard([{"received_at": past.isoformat()}])
        self.assertAlmostEqual(age, 120, delta=5)

    def test_future_received_at_is_never_negative(self):
        future = datetime.now(timezone.utc) + timedelta(minutes=5)
        self.assertEqual(
            events.seconds_since_last_heard([{"received_at": future.isoformat()}]), 0
        )


class FetchEventsTest(unittest.TestCase):
    def test_unset_url_raises_keyerror(self):
        with mock.patch.dict(os.environ, {}, clear=True):
            with self.assertRaises(KeyError):
                events.fetch_events()

    def test_http_error_is_raised(self):
        response = mock.Mock()
        response.raise_for_status.side_effect = requests.exceptions.HTTPError()
        with mock.patch.dict(os.environ, {"SECURITY_NODE_URL": "http://x"}):
            with mock.patch("requests.get", return_value=response):
                with self.assertRaises(requests.exceptions.HTTPError):
                    events.fetch_events()

    def test_requests_the_events_route_with_a_timeout(self):
        response = mock.Mock()
        response.json.return_value = [{"seq": 1}]
        with mock.patch.dict(os.environ, {"SECURITY_NODE_URL": "http://x:8000"}):
            with mock.patch("requests.get", return_value=response) as get:
                self.assertEqual(events.fetch_events(), [{"seq": 1}])
        get.assert_called_once_with("http://x:8000/events", timeout=5)


class PageErrorMessagesTest(unittest.TestCase):
    """Runs app.py headlessly and checks the message shown for each failure."""

    def run_page(self, side_effect=None, return_value=None):
        from streamlit.testing.v1 import AppTest

        with mock.patch("events.fetch_events", side_effect=side_effect,
                        return_value=return_value):
            return AppTest.from_file(
                os.path.join(DASHBOARD_DIR, "app.py"), default_timeout=10
            ).run()

    def test_url_not_set(self):
        at = self.run_page(side_effect=KeyError("SECURITY_NODE_URL"))
        self.assertIn("SECURITY_NODE_URL not set", at.error[0].value)

    def test_timeout(self):
        at = self.run_page(side_effect=requests.exceptions.Timeout())
        self.assertIn("timed out", at.error[0].value)

    def test_unreachable(self):
        at = self.run_page(side_effect=requests.exceptions.ConnectionError())
        self.assertIn("unreachable", at.error[0].value)

    def test_http_error_shows_status_code(self):
        response = mock.Mock(status_code=404)
        err = requests.exceptions.HTTPError(response=response)
        at = self.run_page(side_effect=err)
        self.assertIn("404", at.error[0].value)

    def test_empty_list_shows_no_events(self):
        at = self.run_page(return_value=[])
        self.assertIn("No events yet", at.info[0].value)

    def test_events_show_table_and_gap_warning(self):
        rows = [
            {"device_id": "N1", "seq": 13, "seq_valid": True, "sensor_type": "pir",
             "timestamp": None, "received_at": "2026-11-09T14:03:22"},
            {"device_id": "N1", "seq": 5, "seq_valid": True, "sensor_type": "reed",
             "timestamp": 1730592000, "received_at": "2026-11-09T14:00:00"},
        ]
        at = self.run_page(return_value=rows)
        self.assertEqual(len(at.exception), 0)
        self.assertIn("7 event(s) may be missing", at.warning[0].value)


if __name__ == "__main__":
    unittest.main()
