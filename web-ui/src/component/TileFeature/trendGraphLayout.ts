import type { IHassHistoryPoint } from '@/stores/haHistory';

interface TrendPoint { timestamp: number; value: number }
interface TrendSegment { points: TrendPoint[]; start: number; end: number }

/** State history is irregular: unavailable markers, rather than time gaps, break it. */
export function createTrendGraphPaths(history: readonly IHassHistoryPoint[], fallback: readonly number[], now: number, width: number) {
    const end = now, start = end - 24 * 60 * 60 * 1000;
    const all = history.filter((point) => Number.isFinite(point.timestamp) && point.timestamp <= end);
    const visibleStart = all.findIndex((point) => point.timestamp >= start);
    let visible = visibleStart < 0 ? [] : all.slice(visibleStart);
    if (visibleStart > 0 && visible[0].timestamp > start) visible.unshift({ ...all[visibleStart - 1], timestamp: start });
    if (!visible.length && all.length) visible = [{ ...all[all.length - 1], timestamp: start }];
    const source = visible.length ? visible : fallback.map((value, index) => ({ timestamp: start + (fallback.length > 1 ? index / (fallback.length - 1) : 1) * (end - start), value }));
    const segments: TrendSegment[] = [];
    let segment: TrendSegment | undefined;
    for (const point of source) {
        if (typeof point.value !== 'number' || !Number.isFinite(point.value)) {
            if (segment) segment.end = point.timestamp;
            segment = undefined;
            continue;
        }
        if (!segment) {
            segment = { points: [], start: point.timestamp, end };
            segments.push(segment);
        }
        segment.points.push({ timestamp: point.timestamp, value: point.value });
    }
    if (!segments.length) return { line: '', area: '' };
    const sampled = segments.map((item) => ({ ...item, points: sampleTrend(item.points, start, end, width) }));
    const values = sampled.flatMap((item) => item.points.map((point) => point.value));
    const minValue = Math.min(...values), maxValue = Math.max(...values);
    const dataRange = maxValue - minValue || minValue * 0.1;
    const max = maxValue + dataRange * 0.1;
    let min = minValue - dataRange * 0.1, origin = 1;
    if (max < 0) origin = 0;
    else if (min < 0) origin = max / (max - min || 1);
    else min = Math.max(0, min);
    const range = max - min || 1;
    const x = (time: number) => Math.max(0, Math.min(1, (time - start) / (end - start))) * 100;
    const paths = sampled.map((item) => {
        const coords = item.points.map((point) => ({ x: x(point.timestamp), y: 1.2 + (1 - (point.value - min) / range) * 33.6 }));
        const first = coords[0], last = coords[coords.length - 1], startX = x(item.start), endX = x(item.end);
        let line = `M ${startX} ${first.y} L ${first.x} ${first.y}`;
        for (let index = 0; index < coords.length; index++) {
            const current = coords[index], next = coords[index + 1];
            line += ` Q ${current.x} ${current.y} ${next ? (current.x + next.x) / 2 : current.x} ${next ? (current.y + next.y) / 2 : current.y}`;
        }
        line += ` L ${endX} ${last.y}`;
        return { line, area: `${line} L ${endX} ${35 * origin} L ${startX} ${35 * origin} Z` };
    });
    return { line: paths.map((item) => item.line).join(' '), area: paths.map((item) => item.area).join(' ') };
}

function sampleTrend(source: TrendPoint[], start: number, end: number, width: number) {
    const details = Math.max(10, width / 5, 24);
    if (source.length <= details) return source;
    const span = Math.floor((end - start) / 1000), desired = Math.ceil(span / details);
    const frames = [1,2,3,5,10,15,20,30,60,120,180,300,600,900,1200,1800,3600,7200,10800,14400,21600,28800,43200,86400];
    const candidates = frames.filter((size) => size <= desired);
    let step = candidates[candidates.length - 1] ?? 1;
    if (desired >= 86400) step = Math.floor(desired / 86400) * 86400;
    while (true) {
        const result: TrendPoint[] = [];
        for (let first = 0; first < source.length;) {
            const frame = Math.floor(source[first].timestamp / 1000 / step);
            let last = first + 1;
            while (last < source.length && Math.floor(source[last].timestamp / 1000 / step) === frame) last++;
            let low = first, high = first;
            for (let index = first + 1; index < last; index++) {
                if (source[index].value < source[low].value) low = index;
                if (source[index].value > source[high].value) high = index;
            }
            if (low < high) result.push(source[low], source[high]);
            else if (high < low) result.push(source[high], source[low]);
            else result.push(source[low]);
            first = last;
        }
        if (result.length <= 384 || step > span) return result;
        step *= 2;
    }
}
