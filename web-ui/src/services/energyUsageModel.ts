import type { EnergyBucket, EnergyData, EnergyFlow, EnergyMeter } from '@/types/energy';
import { buildEnergyBuckets, pointTime } from './energyModel';
import { energyUsageBucketBounds, getEnergyUsageTimePolicy } from './energyUsageTimeRange';

export type EnergyUsageKind = 'batteryIn' | 'gridOut' | 'solar' | 'batteryOut' | 'gridIn' | 'home';
export type EnergyUsageLabel = 'solar' | 'home' | 'combinedGrid' | 'combinedBattery';
export interface EnergyUsageSeries {
    id: string;
    kind: EnergyUsageKind;
    colorIndex: number;
    statisticId?: string;
    nameStatisticId?: string;
    sourceName?: string;
    suffix?: 'charged' | 'discharged' | 'consumed' | 'exported';
    label?: EnergyUsageLabel;
    values: Map<number, number>;
}
export interface EnergyUsageSegment {
    series: EnergyUsageSeries;
    from: number;
    to: number;
    roundTop: boolean;
    roundBottom: boolean;
    joinTop: boolean;
    joinBottom: boolean;
}

const STACK_ORDER: EnergyUsageKind[] = ['batteryIn', 'gridOut', 'solar', 'batteryOut', 'gridIn', 'home'];

function aggregateUsage(buckets: EnergyBucket[], series: EnergyUsageSeries[], data: EnergyData) {
    const { period } = getEnergyUsageTimePolicy(data.range, data.timeZone);
    if (period === data.period) return { buckets, series };
    const groups = new Map<number, EnergyBucket>();
    const startByBucket = new Map<number, number>();
    for (const bucket of buckets) {
        const bounds = energyUsageBucketBounds(bucket.start, period, data.timeZone);
        const start = Math.max(bounds.start, data.range.start.getTime());
        const end = Math.min(bounds.end, data.range.end.getTime());
        if (end <= start) continue;
        startByBucket.set(bucket.start, start);
        const group = groups.get(start);
        if (!group) groups.set(start, { ...bucket, start, end });
        else for (const key of Object.keys(bucket) as (keyof EnergyBucket)[]) {
            if (key !== 'start' && key !== 'end') group[key as keyof EnergyFlow] += bucket[key];
        }
    }
    return {
        buckets: [...groups.values()].sort((a, b) => a.start - b.start),
        series: series.map((item) => {
            const values = new Map<number, number>();
            for (const [time, value] of item.values) {
                const start = startByBucket.get(time);
                if (start !== undefined) values.set(start, (values.get(start) ?? 0) + value);
            }
            return { ...item, values };
        }).filter((item) => item.values.size),
    };
}

/** Keep per-source attribution unless energy sent elsewhere makes it ambiguous. */
function allocateConsumption(series: EnergyUsageSeries[], buckets: EnergyBucket[], used: (bucket: EnergyBucket) => number, notUsed: (bucket: EnergyBucket) => number) {
    const combined = new Map<number, number>();
    for (const bucket of buckets) {
        if (Math.round(notUsed(bucket) * 1000) === 0) continue;
        const total = series.reduce((sum, item) => sum + (item.values.get(bucket.start) ?? 0), 0);
        const contributors = series.filter((item) => (item.values.get(bucket.start) ?? 0) > total * 0.01);
        series.forEach((item) => item.values.delete(bucket.start));
        if (contributors.length === 1) contributors[0].values.set(bucket.start, used(bucket));
        else if (Math.round(used(bucket) * 1000) !== 0) combined.set(bucket.start, used(bucket));
    }
    return combined;
}

export function buildEnergyUsageModel(data: EnergyData) {
    // HA retains the first value for duplicate timestamps. Apply this to both
    // the allocation inputs and the individual series so their totals agree.
    const statistics = Object.fromEntries(Object.entries(data.statistics).map(([id, points]) => {
        const unique = new Map<number, typeof points[number]>();
        for (const point of points) {
            const start = pointTime(point.start);
            if (Number.isFinite(start) && typeof point.change === 'number' && Number.isFinite(point.change) && !unique.has(start)) unique.set(start, point);
        }
        return [id, [...unique.values()]];
    }));
    const buckets = buildEnergyBuckets({ ...data, statistics });
    const series: EnergyUsageSeries[] = [];
    const indices: Partial<Record<EnergyUsageKind, number>> = {};
    const readValues = (meters: EnergyMeter[]) => {
        const values = new Map<number, number>();
        for (const meter of meters) for (const point of statistics[meter.id] ?? []) {
            const start = pointTime(point.start);
            values.set(start, (values.get(start) ?? 0) + point.change!);
        }
        return values;
    };
    const addMeterSeries = (kind: EnergyUsageKind, meters: EnergyMeter[], suffix?: EnergyUsageSeries['suffix'], nameStatisticId?: string) => {
        if (!meters.length) return;
        const primary = meters[0];
        const colorIndex = indices[kind] ?? 0;
        indices[kind] = colorIndex + 1;
        series.push({ id: `${kind}:${primary.group}:${primary.id}`, kind, colorIndex, statisticId: primary.id, nameStatisticId, sourceName: primary.sourceName, suffix, values: readValues(meters) });
    };
    for (const [group, source] of data.sources.entries()) {
        const meters = data.meters.filter((meter) => meter.group === group);
        if (source.type === 'grid') {
            const imports = meters.filter((meter) => meter.role === 'gridIn');
            const exports = meters.filter((meter) => meter.role === 'gridOut');
            imports.forEach((meter) => addMeterSeries('gridIn', [meter], source.name && exports.length ? 'consumed' : undefined));
            exports.forEach((meter) => addMeterSeries('gridOut', [meter], source.name && imports.length ? 'exported' : undefined));
        } else if (source.type === 'battery') {
            const totalCharge = meters.filter((meter) => meter.role === 'batteryIn');
            const totalDischarge = meters.filter((meter) => meter.role === 'batteryOut');
            const directional = !totalCharge.length && !totalDischarge.length;
            const charge = directional ? meters.filter((meter) => meter.role === 'gridToBattery' || meter.role === 'solarToBattery') : totalCharge;
            const discharge = directional ? meters.filter((meter) => meter.role === 'batteryToHome') : totalDischarge;
            // Directional batteries use the same inferred name for both flows.
            const primaryId = charge[0]?.id ?? discharge[0]?.id;
            addMeterSeries('batteryIn', charge, source.name || directional ? 'charged' : undefined, directional ? primaryId : undefined);
            addMeterSeries('batteryOut', discharge, source.name || directional ? 'discharged' : undefined, directional ? primaryId : undefined);
            // An export-only battery has no consumption bar, but still occupies
            // its configured source index in HA's discharge palette.
            if (directional && !discharge.length && meters.some((meter) => meter.role === 'batteryToGrid')) indices.batteryOut = (indices.batteryOut ?? 0) + 1;
        }
    }

    const batterySeries = series.filter((item) => item.kind === 'batteryOut');
    const measuredHome = data.meters.filter((meter) => meter.role === 'batteryToHome');
    const measuredValues = readValues(measuredHome);
    const inferredBatteries = measuredHome.length
        ? batterySeries.filter((item) => data.meters.some((meter) => meter.id === item.statisticId && meter.role === 'batteryOut'))
        : batterySeries;
    const usedBattery = (bucket: EnergyBucket) => bucket.usedBattery - Math.max(0, measuredValues.get(bucket.start) ?? 0);
    const batteryRaw = new Map(buckets.map((bucket) => [bucket.start, inferredBatteries.reduce((sum, item) => sum + (item.values.get(bucket.start) ?? 0), 0)]));
    const combinedBattery = allocateConsumption(inferredBatteries, buckets, usedBattery, (bucket) => (batteryRaw.get(bucket.start) ?? 0) - usedBattery(bucket));
    if (combinedBattery.size) series.push({ id: 'combinedBattery', kind: 'batteryOut', colorIndex: 0, label: 'combinedBattery', values: combinedBattery });

    if (data.meters.some((meter) => ['batteryIn', 'gridToBattery', 'solarToBattery'].includes(meter.role))) {
        const grids = series.filter((item) => item.kind === 'gridIn');
        const combinedGrid = allocateConsumption(grids, buckets, (bucket) => bucket.usedGrid, (bucket) => measuredHome.length ? bucket.gridIn - bucket.usedGrid : bucket.gridToBattery);
        if (combinedGrid.size) series.push({ id: 'combinedGrid', kind: 'gridIn', colorIndex: 0, label: 'combinedGrid', values: combinedGrid });
    }
    if (data.meters.some((meter) => meter.role === 'solar')) series.push({ id: 'solar', kind: 'solar', colorIndex: 0, label: 'solar', values: new Map(buckets.map((bucket) => [bucket.start, bucket.usedSolar])) });
    if (data.meters.some((meter) => meter.role === 'home')) series.push({ id: 'home', kind: 'home', colorIndex: 0, label: 'home', values: new Map(buckets.map((bucket) => [bucket.start, bucket.usedOther])) });
    for (const item of series) if (item.kind === 'batteryIn' || item.kind === 'gridOut') {
        item.values.forEach((value, start) => item.values.set(start, -value));
    }
    return aggregateUsage(buckets, series.filter((item) => item.values.size).sort((a, b) => STACK_ORDER.indexOf(a.kind) - STACK_ORDER.indexOf(b.kind)), data);
}

export function stackEnergyUsage(series: EnergyUsageSeries[], start: number): EnergyUsageSegment[] {
    let positive = 0, negative = 0;
    const segments: EnergyUsageSegment[] = [];
    for (const item of series) {
        const value = item.values.get(start) ?? 0;
        if (!value) continue;
        const from = value > 0 ? positive : negative;
        segments.push({ series: item, from, to: from + value, roundTop: false, roundBottom: false, joinTop: false, joinBottom: false });
        if (value > 0) positive += value;
        else negative += value;
    }
    const positives = segments.filter((segment) => segment.to > segment.from);
    const negatives = segments.filter((segment) => segment.to < segment.from);
    positives.forEach((segment, index) => {
        segment.roundTop = index === positives.length - 1;
        segment.joinTop = !segment.roundTop;
        segment.joinBottom = index > 0 || negatives.length > 0;
    });
    negatives.forEach((segment, index) => {
        segment.roundBottom = index === negatives.length - 1;
        segment.joinTop = index > 0 || positives.length > 0;
        segment.joinBottom = !segment.roundBottom;
    });
    return segments;
}

export { createChartBarPath as energyUsageBarPath } from '@/utils/chartBarPath';

export { energyUsageTimeTicks } from './energyUsageTimeRange';
