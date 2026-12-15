import type { THassStatisticsPeriod } from '@/types/statistics';
import { statisticsTimestamp as timestamp, statisticsPeriodEnd as periodEnd } from './statisticsTimeAxis';
import type { StatisticsDataset, StatisticsPlotPoint } from './statisticsSeries';

/** Build the axis independently of recorder data, including missing intervals. */
export function createStatisticsBarWindow(end: Date, period: THassStatisticsPeriod, landscape: boolean) {
    const cursor = new Date(end);
    cursor.setSeconds(0, 0);
    if (period === '5minute') cursor.setMinutes(Math.floor(cursor.getMinutes() / 5) * 5);
    else {
        cursor.setMinutes(0);
        if (period !== 'hour') {
            cursor.setHours(0);
            if (period === 'week') cursor.setDate(cursor.getDate() - (cursor.getDay() + 6) % 7);
            else if (period === 'month') cursor.setDate(1);
        }
    }
    const points: { start: number; end: number }[] = [];
    for (let index = 0; index < (landscape ? 8 : 5); index++) {
        const start = cursor.getTime();
        points.unshift({ start, end: periodEnd(start, period) });
        if (period === 'month') cursor.setMonth(cursor.getMonth() - 1);
        else if (period === 'week') cursor.setDate(cursor.getDate() - 7);
        else if (period === 'day') cursor.setDate(cursor.getDate() - 1);
        else cursor.setTime(start - (period === '5minute' ? 300_000 : 3_600_000));
    }
    return points;
}

/** Count time groups, not the number of entities or selected statistic types. */
export function resolveStatisticsBarWindow(datasets: StatisticsDataset[], end: Date, period: THassStatisticsPeriod, landscape: boolean) {
    const fixed = createStatisticsBarWindow(end, period, landscape);
    const current = fixed[fixed.length - 1];
    const buckets = new Map<number, { start: number; end: number }>();
    for (const dataset of datasets) for (const point of dataset.points) {
        const time = timestamp(point.start);
        if (!Number.isFinite(time)) continue;
        if (point.source === 'current-state') {
            if (time >= current.start && time < current.end) buckets.set(current.start, current);
        } else {
            const rawEnd = timestamp(point.end);
            buckets.set(time, { start: time, end: rawEnd > time ? rawEnd : periodEnd(time, period) });
        }
    }
    const sparse = buckets.size > 0 && buckets.size < fixed.length;
    return { window: sparse ? [...buckets.values()].sort((a, b) => a.start - b.start) : fixed, sparse };
}

/** Only fill predefined slots. Older samples never replace missing intervals. */
export function limitStatisticsBarDatasets(datasets: StatisticsDataset[], window: { start: number; end: number }[]): StatisticsDataset[] {
    const visible = new Set(window.map((point) => point.start));
    const latest = window[window.length - 1];
    return datasets.map((dataset) => {
        const points = new Map<number, StatisticsPlotPoint>();
        for (const point of dataset.points) {
            const start = timestamp(point.start);
            if (point.source === 'current-state') {
                // A live snapshot fills the current bucket, never another axis slot.
                if (latest && start >= latest.start && start < latest.end) points.set(latest.start, { ...point, start: latest.start });
            } else if (visible.has(start)) points.set(start, point);
        }
        return { ...dataset, points: [...points.values()].sort((a, b) => timestamp(a.start) - timestamp(b.start)) };
    }).filter((dataset) => dataset.points.length > 0);
}

export function computeStatisticsBarLayout(
    window: { start: number; end: number }[],
    seriesCount: number,
    plotLeft: number,
    plotRight: number,
    continuous = false,
) {
    const start = window[0].start;
    const end = Math.max(...window.map((point) => point.end));
    const scale = (plotRight - plotLeft) / (end - start || 1);
    const step = (plotRight - plotLeft) / Math.max(window.length, 1);
    const duration = Math.min(...window.map((point) => point.end - point.start));
    const slots = new Map(window.map((point, index) => [point.start, {
        center: continuous ? plotLeft + ((point.start + point.end) / 2 - start) * scale : plotLeft + (index + 0.5) * step,
        width: (continuous ? duration * scale : step) * 0.7,
    }]));
    return {
        range: { start: new Date(start), end: new Date(end) },
        timeTicks: [...slots].map(([time, slot]) => ({ time, position: slot.center })),
        barFor(point: StatisticsPlotPoint, seriesIndex: number) {
            const slot = slots.get(timestamp(point.start));
            if (!slot) return undefined;
            const widthPerSeries = slot.width / Math.max(seriesCount, 1);
            const gap = widthPerSeries * 0.1;
            return { x: slot.center - slot.width / 2 + seriesIndex * widthPerSeries + gap / 2, width: widthPerSeries - gap };
        },
    };
}
