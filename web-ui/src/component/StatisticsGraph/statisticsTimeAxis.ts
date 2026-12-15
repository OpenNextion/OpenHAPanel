import type { THassStatisticsPeriod } from '@/types/statistics';

export interface StatisticsTimeRange { start: Date; end: Date }
export interface StatisticsTimeTick { time: number; label: string; major: boolean }

export function statisticsTimestamp(value: number | string | undefined) {
    if (typeof value === 'number') return value;
    if (!value?.trim()) return NaN;
    const numeric = Number(value);
    return Number.isFinite(numeric) ? numeric : Date.parse(value);
}

export function statisticsPeriodEnd(start: number, period: THassStatisticsPeriod) {
    const end = new Date(start);
    if (period === 'month') end.setMonth(end.getMonth() + 1);
    else if (period === 'week') end.setDate(end.getDate() + 7);
    else if (period === 'day') end.setDate(end.getDate() + 1);
    else return start + (period === '5minute' ? 300_000 : 3_600_000);
    return end.getTime();
}

const DAY = 86_400_000;
const monthFormat = new Intl.DateTimeFormat('en-US', { month: 'long' });
const monthYearFormat = new Intl.DateTimeFormat('en-US', { month: 'long', year: 'numeric' });
const shortMonthFormat = new Intl.DateTimeFormat('en-US', { month: 'short' });
const shortMonthYearFormat = new Intl.DateTimeFormat('en-US', { month: 'short', year: 'numeric' });
const dateFormat = new Intl.DateTimeFormat('en-US', { month: 'short', day: 'numeric' });
const timeFormat = new Intl.DateTimeFormat('en-US', { hour: '2-digit', minute: '2-digit', hourCycle: 'h23' });

export function formatStatisticsTimeTick(time: number, range: StatisticsTimeRange, period: THassStatisticsPeriod): StatisticsTimeTick {
    const date = new Date(time);
    const span = range.end.getTime() - range.start.getTime();
    if (period === 'month') return { time, label: date.getMonth() === 0 ? shortMonthYearFormat.format(date) : shortMonthFormat.format(date), major: date.getMonth() === 0 };
    if (span >= 88 * DAY) return { time, label: date.getMonth() === 0 ? monthYearFormat.format(date) : monthFormat.format(date), major: date.getMonth() === 0 };
    const midnight = date.getHours() === 0 && date.getMinutes() === 0;
    return { time, label: span >= 2 * DAY || midnight ? dateFormat.format(date) : timeFormat.format(date), major: midnight };
}

/** Calendar-aligned English ticks; the data span controls their interval/count. */
export function computeStatisticsTimeTicks(range: StatisticsTimeRange, period: THassStatisticsPeriod, maxTicks = 7): StatisticsTimeTick[] {
    const start = range.start.getTime(), end = range.end.getTime();
    if (!Number.isFinite(start) || !Number.isFinite(end) || end < start) return [];
    const span = end - start;
    const intervals = Math.max(1, maxTicks - 1);
    const ticks: StatisticsTimeTick[] = [];
    const monthly = period === 'month' || span >= 88 * DAY;
    const format = (time: number) => formatStatisticsTimeTick(time, range, period);
    if (monthly) {
        const firstMonth = range.start.getFullYear() * 12 + range.start.getMonth();
        const lastMonth = range.end.getFullYear() * 12 + range.end.getMonth();
        const wanted = Math.max(1, Math.ceil((lastMonth - firstMonth) / intervals));
        const step = [1, 2, 3, 6, 12].find((value) => value >= wanted) ?? Math.ceil(wanted / 12) * 12;
        const cursor = new Date(range.start);
        cursor.setDate(1);
        cursor.setHours(0, 0, 0, 0);
        if (cursor.getTime() < start) cursor.setMonth(cursor.getMonth() + 1);
        while (cursor.getTime() <= end) {
            ticks.push(format(cursor.getTime()));
            cursor.setMonth(cursor.getMonth() + step);
        }
    } else if (span >= 2 * DAY) {
        const wanted = span / DAY / intervals;
        const candidates = period === 'week' ? [7, 14, 28, 56] : [1, 2, 3, 7, 14, 30, 60];
        const step = candidates.find((value) => value >= wanted) ?? Math.ceil(wanted);
        const cursor = new Date(range.start);
        cursor.setHours(0, 0, 0, 0);
        if (period === 'week') cursor.setDate(cursor.getDate() + (8 - cursor.getDay()) % 7);
        if (cursor.getTime() < start) cursor.setDate(cursor.getDate() + (period === 'week' ? 7 : 1));
        while (cursor.getTime() <= end) {
            ticks.push(format(cursor.getTime()));
            cursor.setDate(cursor.getDate() + step);
        }
    } else {
        const wanted = span / intervals;
        const step = [60_000, 300_000, 600_000, 900_000, 1_800_000, 3_600_000, 7_200_000, 10_800_000, 14_400_000, 21_600_000, 43_200_000].find((value) => value >= wanted) ?? DAY;
        // Align hours to local midnight, including zones with half-hour offsets.
        const midnight = new Date(range.start);
        midnight.setHours(0, 0, 0, 0);
        const first = midnight.getTime() + Math.ceil((start - midnight.getTime()) / step) * step;
        for (let time = first; time <= end; time += step) ticks.push(format(time));
    }
    // Sparse or unaligned data still needs labels at its actual bounds. Avoid
    // repeating a month label for a single monthly bucket.
    if (!ticks.length) ticks.push(format(start));
    if (ticks.length === 1 && end > start) {
        const last = format(end);
        if (last.label !== ticks[0].label) ticks.push(last);
    }
    return ticks;
}
