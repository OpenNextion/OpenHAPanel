import type { EnergyData, EnergyRange } from '@/types/energy';

export type EnergyUsagePeriod = 'hour' | 'day' | 'week' | 'month' | 'year';
type CalendarUnit = 'hour' | 'day' | 'month' | 'year';
interface CalendarParts { year: number; month: number; day: number; hour: number; minute: number; second: number }
export interface EnergyUsageTimePolicy {
    period: EnergyUsagePeriod;
    sourcePeriod: EnergyData['period'];
    tickUnit: CalendarUnit;
    tickStep: number;
}
const DAY = 86_400_000;
const formatters = new Map<string, Intl.DateTimeFormat>();

function calendarParts(time: number, timeZone: string): CalendarParts {
    let formatter = formatters.get(timeZone);
    if (!formatter) {
        formatter = new Intl.DateTimeFormat('en-GB', { timeZone, year: 'numeric', month: 'numeric', day: 'numeric', hour: 'numeric', minute: 'numeric', second: 'numeric', hourCycle: 'h23' });
        formatters.set(timeZone, formatter);
    }
    return Object.fromEntries(formatter.formatToParts(time).filter((part) => part.type !== 'literal').map((part) => [part.type, Number(part.value)])) as unknown as CalendarParts;
}
function wallTime(parts: CalendarParts) {
    return Date.UTC(parts.year, parts.month - 1, parts.day, parts.hour, parts.minute, parts.second);
}
function instant(wall: number, timeZone: string) {
    let time = wall;
    for (let iteration = 0; iteration < 4; iteration++) {
        const next = wall - (wallTime(calendarParts(time, timeZone)) - time);
        if (next === time) break;
        time = next;
    }
    return time;
}
function advance(time: number, unit: CalendarUnit, step: number, timeZone: string) {
    const wall = new Date(wallTime(calendarParts(time, timeZone)));
    if (unit === 'hour') wall.setUTCHours(wall.getUTCHours() + step);
    else if (unit === 'day') wall.setUTCDate(wall.getUTCDate() + step);
    else if (unit === 'month') wall.setUTCMonth(wall.getUTCMonth() + step);
    else wall.setUTCFullYear(wall.getUTCFullYear() + step);
    return instant(wall.getTime(), timeZone);
}

/** Calendar-day counts avoid selecting a different rule across a DST change. */
export function getEnergyUsageTimePolicy(range: EnergyRange, timeZone: string): EnergyUsageTimePolicy {
    const days = Math.max(1, Math.ceil((wallTime(calendarParts(range.end.getTime(), timeZone)) - wallTime(calendarParts(range.start.getTime(), timeZone))) / DAY));
    if (days <= 2) return { period: 'hour', sourcePeriod: 'hour', tickUnit: days === 1 ? 'hour' : 'day', tickStep: days === 1 ? 6 : 1 };
    if (days <= 30) return { period: 'day', sourcePeriod: 'day', tickUnit: 'day', tickStep: days <= 7 ? 1 : days <= 16 ? 4 : 7 };
    // Attribute consumption before rolling daily/monthly inputs into weeks/years.
    if (days < 90) return { period: 'week', sourcePeriod: 'day', tickUnit: 'day', tickStep: 14 };
    if (days < 730) return { period: 'month', sourcePeriod: 'month', tickUnit: 'month', tickStep: days < 180 ? 1 : days < 365 ? 2 : 6 };
    return { period: 'year', sourcePeriod: 'month', tickUnit: 'year', tickStep: 1 };
}

export function energyUsageBucketBounds(time: number, period: EnergyUsagePeriod, timeZone: string) {
    const parts = calendarParts(time, timeZone);
    parts.minute = parts.second = 0;
    if (period !== 'hour') parts.hour = 0;
    if (period === 'month' || period === 'year') parts.day = 1;
    if (period === 'year') parts.month = 1;
    let wall = wallTime(parts);
    if (period === 'week') wall -= ((new Date(wall).getUTCDay() + 6) % 7) * DAY;
    const start = instant(wall, timeZone);
    return { start, end: advance(start, period === 'week' ? 'day' : period, period === 'week' ? 7 : 1, timeZone) };
}

/** Fixed policy density, English labels, and HA calendar boundaries. */
export function energyUsageTimeTicks(start: number, end: number, timeZone: string) {
    if (!Number.isFinite(start) || !Number.isFinite(end) || end <= start) return [];
    const policy = getEnergyUsageTimePolicy({ start: new Date(start), end: new Date(end) }, timeZone);
    const date = new Intl.DateTimeFormat('en-US', { timeZone, month: 'short', day: 'numeric' });
    const time = new Intl.DateTimeFormat('en-US', { timeZone, hour: '2-digit', minute: '2-digit', hourCycle: 'h23' });
    const month = new Intl.DateTimeFormat('en-US', { timeZone, month: 'short' });
    const year = new Intl.DateTimeFormat('en-US', { timeZone, year: 'numeric' });
    const label = (value: number) => {
        const p = calendarParts(value, timeZone);
        const midnight = p.hour === 0 && p.minute === 0;
        return { time: value, label: policy.tickUnit === 'year' ? year.format(value) : policy.tickUnit === 'month' ? (p.month === 1 ? `${month.format(value)} ${year.format(value)}` : month.format(value)) : policy.tickUnit === 'hour' && !midnight ? time.format(value) : date.format(value), major: policy.tickUnit === 'year' || (policy.tickUnit === 'month' ? p.month === 1 : midnight) };
    };
    const ticks = [label(start)];
    const p = calendarParts(start, timeZone);
    p.minute = p.second = 0;
    if (policy.tickUnit === 'hour') p.hour = Math.floor(p.hour / policy.tickStep) * policy.tickStep;
    else p.hour = 0;
    if (policy.tickUnit === 'month' || policy.tickUnit === 'year') p.day = 1;
    if (policy.tickUnit === 'year') p.month = 1;
    let cursor = instant(wallTime(p), timeZone);
    while (cursor <= start) cursor = advance(cursor, policy.tickUnit, policy.tickStep, timeZone);
    while (cursor < end) {
        ticks.push(label(cursor));
        const next = advance(cursor, policy.tickUnit, policy.tickStep, timeZone);
        if (next <= cursor) break;
        cursor = next;
    }
    return ticks;
}
