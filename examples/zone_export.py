"""Print an offline time-zone excerpt and calendar export memory use."""
from datetime import date, datetime, timedelta, timezone
from zoneinfo import ZoneInfo
import tracemalloc

from icalendar import Calendar, Event, Timezone


def main():
    zone = ZoneInfo('Europe/Berlin')
    first, last = date(2024, 1, 1), date(2025, 1, 1)
    component = Timezone.from_tzinfo(zone, first_date=first, last_date=last)
    spring = component.daylight[0]
    transition = (spring.DTSTART - spring.TZOFFSETFROM).replace(tzinfo=timezone.utc)
    print('encoded spring switch:', transition.isoformat())
    calendar = Calendar()
    start = datetime(2024, 3, 31, 5, tzinfo=zone)
    for i in range(6000):
        event = Event()
        event.add('uid', f'opening-{i}@calendar.example')
        event.add('dtstamp', datetime(2024, 1, 1, tzinfo=timezone.utc))
        event.add('dtstart', start + timedelta(minutes=i))
        event.add('duration', timedelta(minutes=25))
        event.add('summary', 'Opening preparation')
        calendar.add_component(event)
    tracemalloc.start()
    calendar.add_missing_timezones(first, last)
    peak = tracemalloc.get_traced_memory()[1]
    tracemalloc.stop()
    print('timezone discovery peak:', peak)


if __name__ == '__main__':
    main()
