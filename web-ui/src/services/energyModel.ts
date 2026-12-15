import type { EnergySource, EnergyMeter, EnergyRole, EnergyData, EnergyFlow, EnergyBucket } from '@/types/energy';
import type { IHassStatisticPoint } from '@/types/statistics';

export function extractEnergyMeters(sources: EnergySource[]): EnergyMeter[] {
    const meters: EnergyMeter[] = [];
    sources.forEach((source, group) => {
        const add = (id: unknown, role: EnergyRole, sign: 1 | -1 = 1) => {
            if (typeof id === 'string' && id) meters.push({ id, type: source.type, role, sign, sourceName: source.name, group, unit: '' });
        };
        if (source.type === 'grid') {
            add(source.stat_energy_from, 'gridIn'); add(source.stat_energy_to, 'gridOut', -1);
            for (const flow of (Array.isArray(source.flow_from) ? source.flow_from : [])) add(flow.stat_energy_from, 'gridIn');
            for (const flow of (Array.isArray(source.flow_to) ? source.flow_to : [])) add(flow.stat_energy_to, 'gridOut', -1);
        } else if (source.type === 'battery') {
            add(source.stat_energy_from, 'batteryOut'); add(source.stat_energy_to, 'batteryIn', -1);
            add(source.stat_energy_from_grid, 'gridToBattery', -1); add(source.stat_energy_from_solar, 'solarToBattery', -1);
            add(source.stat_energy_to_home, 'batteryToHome'); add(source.stat_energy_to_grid, 'batteryToGrid');
        } else if (source.type === 'home') add(source.stat_energy_to, 'home');
        else add(source.stat_energy_from, source.type);
    });
    return meters;
}

export const pointTime = (value: number | string | undefined) => typeof value === 'number' ? value : Date.parse(value ?? '');
export function sumEnergyChanges(points: IHassStatisticPoint[] | undefined): number | null {
    const values = (points ?? []).flatMap((p) => typeof p.change === 'number' && Number.isFinite(p.change) ? [p.change] : []);
    return values.length ? values.reduce((a, b) => a + b, 0) : null;
}

/** Allocate each period separately; exports and battery charging are not home consumption. */
export function calculateEnergyFlow(input: Partial<Record<EnergyRole, number>>): EnergyFlow {
    let grid = Math.max(0, input.gridIn ?? 0), solar = Math.max(0, input.solar ?? 0);
    let returned = Math.max(0, input.gridOut ?? 0);
    let charge = Math.max(0, input.batteryIn ?? 0), battery = Math.max(0, input.batteryOut ?? 0);
    const measuredCharge = Math.max(0, input.gridToBattery ?? 0) + Math.max(0, input.solarToBattery ?? 0);
    const measuredDischarge = Math.max(0, input.batteryToHome ?? 0) + Math.max(0, input.batteryToGrid ?? 0);
    const measuredGridCharge = Math.max(0, input.gridToBattery ?? 0);
    const measuredSolarCharge = Math.max(0, input.solarToBattery ?? 0);
    const measuredGridReturn = Math.max(0, input.batteryToGrid ?? 0);
    const measuredHome = Math.max(0, input.batteryToHome ?? 0);
    // A measured direction only offsets a configured source meter. Battery-to-home
    // remains useful even when there is no grid or solar meter.
    const inferredTotal = grid + solar + battery + measuredHome + (input.gridOut === undefined ? 0 : measuredGridReturn)
        - returned - charge - (input.gridIn === undefined ? 0 : measuredGridCharge) - (input.solar === undefined ? 0 : measuredSolarCharge);
    const inferredRemaining = Math.max(0, inferredTotal - measuredHome);
    const total = Math.max(0, input.home ?? inferredTotal);
    grid = Math.max(0, grid - measuredGridCharge);
    solar = Math.max(0, solar - measuredSolarCharge);
    returned = Math.max(0, returned - measuredGridReturn);
    let gridCharge = Math.min(charge, Math.max(0, grid - inferredRemaining));
    charge -= gridCharge; grid -= gridCharge;
    const solarCharge = Math.min(solar, charge); solar -= solarCharge; charge -= solarCharge;
    const solarReturn = Math.min(solar, returned); solar -= solarReturn; returned -= solarReturn;
    const batteryReturn = Math.min(battery, returned); battery -= batteryReturn;
    const remainingGridCharge = Math.min(grid, charge); gridCharge += remainingGridCharge; grid -= remainingGridCharge;
    let remaining = inferredRemaining;
    const usedSolar = Math.min(remaining, solar); remaining -= usedSolar;
    const inferredBattery = Math.min(remaining, battery); remaining -= inferredBattery;
    const usedBattery = inferredBattery + measuredHome;
    const usedGrid = Math.min(remaining, grid); remaining -= usedGrid;
    return { gridIn: Math.max(0, input.gridIn ?? 0), gridOut: Math.max(0, input.gridOut ?? 0), solar: Math.max(0, input.solar ?? 0), batteryIn: Math.max(0, input.batteryIn ?? 0) + measuredCharge, batteryOut: Math.max(0, input.batteryOut ?? 0) + measuredDischarge, gridToBattery: gridCharge + measuredGridCharge, solarToBattery: solarCharge + measuredSolarCharge, batteryToGrid: batteryReturn + measuredGridReturn, solarToGrid: solarReturn, usedSolar, usedBattery, usedGrid, usedOther: Math.max(0, total - usedSolar - usedBattery - usedGrid), usedTotal: total };
}

export function buildEnergyBuckets(data: EnergyData): EnergyBucket[] {
    const buckets = new Map<number, { end: number; values: Partial<Record<EnergyRole, number>> }>();
    const configuredRoles = Object.fromEntries(data.meters.filter((meter) => meter.type !== 'gas' && meter.type !== 'water' && meter.role !== 'home').map((meter) => [meter.role, 0]));
    for (const meter of data.meters) {
        if (meter.type === 'gas' || meter.type === 'water') continue;
        for (const point of data.statistics[meter.id] ?? []) {
            const start = pointTime(point.start), end = pointTime(point.end);
            if (!Number.isFinite(start) || typeof point.change !== 'number' || !Number.isFinite(point.change)) continue;
            const bucket = buckets.get(start) ?? { end: Number.isFinite(end) ? end : start + 3_600_000, values: { ...configuredRoles } };
            bucket.values[meter.role] = (bucket.values[meter.role] ?? 0) + point.change;
            buckets.set(start, bucket);
        }
    }
    return [...buckets].sort(([a], [b]) => a - b).map(([start, bucket]) => ({ start, end: bucket.end, ...calculateEnergyFlow(bucket.values) }));
}

export function totalEnergyFlow(data: EnergyData): EnergyFlow {
    const total = calculateEnergyFlow({});
    for (const bucket of buildEnergyBuckets(data)) for (const key of Object.keys(total) as (keyof EnergyFlow)[]) total[key] += bucket[key];
    return total;
}

export function energyMeterName(meter: EnergyMeter, data: EnergyData, entityName?: string) {
    return meter.sourceName || entityName || data.metadata[meter.id]?.name || meter.id;
}

export function energyColor(type: string, returned = false) {
    if (type === 'grid') return returned ? 'var(--screen-tone-ha-cover-color)' : 'var(--screen-tone-blue-color)';
    if (type === 'solar') return 'var(--screen-tone-warm-color)';
    if (type === 'battery') return returned ? 'var(--screen-tone-danger-color)' : 'var(--screen-tone-cyan-color)';
    if (type === 'gas') return 'var(--screen-tone-ha-orange-color)';
    if (type === 'water') return 'var(--screen-tone-blue-color)';
    return 'var(--primary-button-bg)';
}
export function formatEnergy(value: number | null, unit = 'kWh', locale?: string, displayPrecision?: number) {
    if (value === null) return '—';
    return `${new Intl.NumberFormat(locale, { minimumFractionDigits: displayPrecision, maximumFractionDigits: displayPrecision ?? 2 }).format(value)} ${unit}`;
}
