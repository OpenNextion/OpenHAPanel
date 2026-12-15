import type { THassStatisticsPeriod, TStatisticsTimeRange } from '@/types/statistics';

export const STATISTICS_TIME_RANGES: Record<THassStatisticsPeriod, TStatisticsTimeRange[]> = {
    '5minute': ['1h', '6h', '12h', '24h'], hour: ['1d', '3d', '7d'], day: ['7d', '15d', '30d', '90d'],
    week: ['1mo', '3mo', '6mo', '12mo'], month: ['1y', '2y', '3y'],
};
export const STATISTICS_DEFAULT_TIME_RANGES: Record<THassStatisticsPeriod, TStatisticsTimeRange> = {
    '5minute': '1h', hour: '1d', day: '30d', week: '6mo', month: '1y',
};

export function getDefaultStatisticsTimeRange(period: THassStatisticsPeriod = 'hour'): TStatisticsTimeRange {
    return STATISTICS_DEFAULT_TIME_RANGES[period] ?? STATISTICS_DEFAULT_TIME_RANGES.hour;
}

const ALL_RANGES = [...new Set(Object.values(STATISTICS_TIME_RANGES).flat())];
const DAYS_PER_UNIT = { h: 1 / 24, d: 1, mo: 30, y: 365 };
const roundDays = (days: number) => Number(days.toFixed(2));

export function statisticsRangeToDays(range: string) {
    const match = /^(\d+)(h|d|mo|y)$/.exec(range);
    if (!match) return 1;
    const days = Number(match[1]) * DAYS_PER_UNIT[match[2] as keyof typeof DAYS_PER_UNIT];
    return Number.isFinite(days) && days > 0 ? roundDays(days) : 1;
}

interface StatisticsRangeData { time_range?: unknown; days_to_show?: unknown; period?: THassStatisticsPeriod }
const isRange = (value: unknown): value is TStatisticsTimeRange => typeof value === 'string' && ALL_RANGES.includes(value as TStatisticsTimeRange);

/** The range selector is Web-only; the device stores a numeric day count. */
export function getStatisticsDaysToShow(data: StatisticsRangeData) {
    if (isRange(data.time_range)) return statisticsRangeToDays(data.time_range);
    return typeof data.days_to_show === 'number' && Number.isFinite(data.days_to_show) && data.days_to_show > 0
        ? roundDays(data.days_to_show) : statisticsRangeToDays(getDefaultStatisticsTimeRange(data.period));
}

export function resolveStatisticsTimeRange(data: StatisticsRangeData): TStatisticsTimeRange | undefined {
    if (isRange(data.time_range)) return data.time_range;
    const days = getStatisticsDaysToShow(data);
    // 24h/1d and 3mo/90d share day counts; the period disambiguates them.
    const candidates = [...(STATISTICS_TIME_RANGES[data.period ?? 'hour'] ?? []), ...ALL_RANGES];
    return candidates.find((range) => statisticsRangeToDays(range) === days);
}
