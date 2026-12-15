import type { IHassStatisticPoint, THassStatisticsPeriod, THassStatisticsType } from '@/types/statistics';
import { statisticsTimestamp, statisticsPeriodEnd, type StatisticsTimeRange } from './statisticsTimeAxis';
import type { StatisticsPlotPoint } from './statisticsSeries';

interface Point { x: number; y: number }
interface Scale { x: number; y: number }

/** Ordinary HA statistics charts share the latest recorded start across entities. */
export function getStatisticsLineEnd(statistics: Readonly<Record<string, readonly IHassStatisticPoint[]>>, now = Date.now()) {
    const starts = Object.values(statistics).flatMap((points) => points.length ? [statisticsTimestamp(points[points.length - 1].start)] : []).filter(Number.isFinite);
    return Math.min(now, Math.max(...starts));
}

export function getStatisticsBandTypes(types: readonly THassStatisticsType[]) {
    if (['min', 'mean', 'max'].filter((type) => types.includes(type as THassStatisticsType)).length < 2) return undefined;
    return { lower: types.includes('min') ? 'min' as const : 'mean' as const, upper: types.includes('max') ? 'max' as const : 'mean' as const };
}

/** Preserve missing values from recorder even though plotted datasets omit them. */
export function getStatisticsLineSegments(
    history: readonly IHassStatisticPoint[],
    plotted: readonly StatisticsPlotPoint[],
    period: THassStatisticsPeriod,
    types: readonly THassStatisticsType[],
    maxTime = Date.now(),
    historyEnd = getStatisticsLineEnd({ history }, maxTime),
): StatisticsPlotPoint[][] {
    const byTime = new Map<number, StatisticsPlotPoint>();
    for (const point of history) {
        const time = statisticsTimestamp(point.start);
        if (Number.isFinite(time) && time <= historyEnd) byTime.set(time, point);
    }
    for (const point of plotted) {
        if (point.source !== 'current-state') continue;
        const time = statisticsTimestamp(point.start);
        if (!Number.isFinite(time) || time > maxTime) continue;
        const existing = byTime.get(time);
        // Temporary endpoints must never replace an explicit recorder gap.
        if (existing && !existing.source) continue;
        byTime.set(time, { ...existing, ...point });
    }

    const segments: StatisticsPlotPoint[][] = [];
    let segment: StatisticsPlotPoint[] | undefined;
    const appendEnd = (stopAt: number, excludeStop = false) => {
        const last = segment?.[segment.length - 1];
        if (!last || last.source) return;
        const start = statisticsTimestamp(last.start);
        const end = statisticsTimestamp(last.end);
        const boundary = Math.min(end > start ? end : statisticsPeriodEnd(start, period), stopAt, historyEnd, maxTime);
        if (boundary > start && (!excludeStop || boundary < stopAt)) segment!.push({ ...last, start: boundary, end: undefined, source: 'statistics-end' });
    };
    const finishSegment = (stopAt: number) => {
        appendEnd(stopAt);
        segment = undefined;
    };
    for (const [time, point] of [...byTime].sort(([left], [right]) => left - right)) {
        if (!types.every((type) => typeof point[type] === 'number' && Number.isFinite(point[type]))) {
            finishSegment(time);
            continue;
        }
        const previous = segment?.[segment.length - 1];
        if (previous) {
            const previousStart = statisticsTimestamp(previous.start);
            const rawEnd = statisticsTimestamp(previous.end);
            const continuousUntil = Math.min(rawEnd > previousStart ? rawEnd : statisticsPeriodEnd(previousStart, period), historyEnd);
            if (point.source !== 'current-state' && time !== continuousUntil) finishSegment(time);
        }
        if (!segment) {
            segment = [];
            segments.push(segment);
        }
        // Keep the recorded value through its own end before approaching now.
        if (point.source === 'current-state') appendEnd(time, true);
        segment.push(point);
    }
    finishSegment(maxTime);
    return segments;
}

export function createStatisticsBandPath(points: { x: number; min: number; max: number }[], scale: Scale = { x: 1, y: 1 }, boundaries?: { lower: Point[]; upper: Point[] }) {
    if (points.length < 2) return '';
    const upper = clipCurve(createContinuousCurve(boundaries?.upper ?? points.map(({ x, max }) => ({ x, y: max })), scale), points[0].x, points[points.length - 1].x);
    const lower = clipCurve(createContinuousCurve(boundaries?.lower ?? points.map(({ x, min }) => ({ x, y: min })), scale), points[0].x, points[points.length - 1].x);
    if (!upper || !lower) return '';
    const bottomEnd = lower.curves[lower.curves.length - 1]?.end ?? lower.start;
    return `${curvePath(upper)} L ${bottomEnd.x} ${bottomEnd.y}`
        + [...lower.curves].reverse().map(({ start, control1, control2 }) => ` C ${control2.x} ${control2.y} ${control1.x} ${control1.y} ${start.x} ${start.y}`).join('') + ' Z';
}

export function getStatisticsLineRange(points: IHassStatisticPoint[], requested: StatisticsTimeRange, _period: THassStatisticsPeriod = 'hour', maxTime = Date.now()) {
    let start = Infinity;
    let end = -Infinity;
    for (const point of points) {
        const time = statisticsTimestamp(point.start);
        if (!Number.isFinite(time) || time > maxTime) continue;
        start = Math.min(start, time);
        end = Math.max(end, time);
    }
    if (!Number.isFinite(start)) return requested;
    // A singleton remains a point; do not invent a full-period history segment.
    return { start: new Date(start), end: new Date(end) };
}

/** HA uses ECharts' constrained smooth=0.4 curve, evaluated in screen pixels. */
export function createStatisticsLinePath(input: Point[], scale: Scale = { x: 1, y: 1 }) {
    const paths: string[] = [];
    let segment: Point[] = [];
    for (const point of input) {
        if (Number.isFinite(point.x) && Number.isFinite(point.y)) segment.push(point);
        else if (segment.length) {
            const curve = createContinuousCurve(segment, scale);
            if (curve) paths.push(curvePath(curve));
            segment = [];
        }
    }
    if (segment.length) {
        const curve = createContinuousCurve(segment, scale);
        if (curve) paths.push(curvePath(curve));
    }
    return paths.join(' ');
}

interface CurveSegment { start: Point; control1: Point; control2: Point; end: Point }
interface Curve { start: Point; curves: CurveSegment[] }

/** Clip the existing boundary curves instead of smoothing each filled run anew. */
function clipCurve(curve: Curve | undefined, left: number, right: number): Curve | undefined {
    if (!curve) return undefined;
    const tolerance = 1e-9;
    const last = curve.curves[curve.curves.length - 1]?.end ?? curve.start;
    if (curve.start.x >= left - tolerance && last.x <= right + tolerance) return curve;
    const lerp = (a: Point, b: Point, t: number): Point => ({ x: a.x + (b.x - a.x) * t, y: a.y + (b.y - a.y) * t });
    const split = (segment: CurveSegment, t: number): [CurveSegment, CurveSegment] => {
        const a = lerp(segment.start, segment.control1, t), b = lerp(segment.control1, segment.control2, t), c = lerp(segment.control2, segment.end, t);
        const d = lerp(a, b, t), e = lerp(b, c, t), middle = lerp(d, e, t);
        return [{ start: segment.start, control1: a, control2: d, end: middle }, { start: middle, control1: e, control2: c, end: segment.end }];
    };
    const atX = (segment: CurveSegment, x: number) => {
        let lo = 0, hi = 1;
        for (let i = 0; i < 48; i++) {
            const t = (lo + hi) / 2;
            if (split(segment, t)[0].end.x < x) lo = t;
            else hi = t;
        }
        return (lo + hi) / 2;
    };
    const curves: CurveSegment[] = [];
    for (let segment of curve.curves) {
        if (segment.end.x <= left + tolerance || segment.start.x >= right - tolerance) continue;
        if (segment.start.x < left - tolerance) segment = split(segment, atX(segment, left))[1];
        if (segment.end.x > right + tolerance) segment = split(segment, atX(segment, right))[0];
        curves.push(segment);
    }
    return curves.length ? { start: curves[0].start, curves } : undefined;
}

function curvePath(curve: Curve) {
    return `M ${curve.start.x} ${curve.start.y}` + curve.curves.map(({ control1, control2, end }) => ` C ${control1.x} ${control1.y} ${control2.x} ${control2.y} ${end.x} ${end.y}`).join('');
}

// Constrained control-point construction follows Apache ECharts line/poly.ts
// (Apache-2.0): https://github.com/apache/echarts/blob/6.0.0/src/chart/line/poly.ts
function createContinuousCurve(input: Point[], scale: Scale): Curve | undefined {
    const unique = new Map<number, Point>();
    for (const point of input) {
        if (Number.isFinite(point.x) && Number.isFinite(point.y)) unique.set(point.x, point);
    }
    const points = [...unique.values()].sort((a, b) => a.x - b.x);
    if (!points.length) return undefined;
    const screen = points.map(({ x, y }) => ({ x: x * scale.x, y: y * scale.y }));
    const unscale = ({ x, y }: Point): Point => ({ x: x / scale.x, y: y / scale.y });
    const constrain = (value: number, a: number, b: number) => Math.max(Math.min(a, b), Math.min(Math.max(a, b), value));
    const curves: CurveSegment[] = [];
    let previous = screen[0];
    let outgoing = previous;
    for (let index = 1; index < screen.length; index++) {
        const current = screen[index];
        const previousLength = Math.hypot(current.x - previous.x, current.y - previous.y);
        if (previousLength ** 2 < 0.5) continue;
        const next = screen[index + 1];
        let incoming = current;
        let nextOutgoing = current;
        if (next) {
            const nextLength = Math.hypot(next.x - current.x, next.y - current.y);
            const ratio = nextLength / (nextLength + previousLength);
            nextOutgoing = {
                x: constrain(current.x + (next.x - previous.x) * 0.4 * ratio, current.x, next.x),
                y: constrain(current.y + (next.y - previous.y) * 0.4 * ratio, current.y, next.y),
            };
            incoming = {
                x: constrain(current.x - (nextOutgoing.x - current.x) * previousLength / nextLength, previous.x, current.x),
                y: constrain(current.y - (nextOutgoing.y - current.y) * previousLength / nextLength, previous.y, current.y),
            };
            nextOutgoing = {
                x: current.x + (current.x - incoming.x) * nextLength / previousLength,
                y: current.y + (current.y - incoming.y) * nextLength / previousLength,
            };
        }
        curves.push({ start: unscale(previous), control1: unscale(outgoing), control2: unscale(incoming), end: unscale(current) });
        previous = current;
        outgoing = nextOutgoing;
    }
    return { start: points[0], curves };
}
