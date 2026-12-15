import type { EnergyData, EnergyMeter, EnergySource } from '@/types/energy';
import type { IHassEntityRegistryDisplayEntry, IHassStateEntry } from '@/types/haRegistry';
import type { IHassStatisticMetadata } from '@/types/statistics';

const VOLUME_UNITS = ['L', 'gal', 'ft³', 'm³', 'CCF', 'MCF'];
const ENERGY_UNITS = ['J', 'kJ', 'MJ', 'GJ', 'mWh', 'Wh', 'kWh', 'MWh', 'GWh', 'TWh', 'cal', 'kcal', 'Mcal', 'Gcal', 'thm'];
type States = ReadonlyMap<string, IHassStateEntry>;

export function getEnergyDisplayUnit(id: string, states: States, metadata: Record<string, IHassStatisticMetadata>): string {
    return String(states.get(id)?.attributes?.unit_of_measurement ?? metadata[id]?.statistics_unit_of_measurement ?? metadata[id]?.unit_of_measurement ?? '');
}

export function getEnergyUnitClass(unit: string): 'energy' | 'volume' | undefined {
    return ENERGY_UNITS.includes(unit) ? 'energy' : VOLUME_UNITS.includes(unit) ? 'volume' : undefined;
}

/** Keep a shared display unit; mixed units fall back to HA's regional defaults. */
export function getEnergyUtilityUnits(meters: EnergyMeter[], states: States, metadata: Record<string, IHassStatisticMetadata>, metric: boolean, gasDeviceIds: string[] = [], electricDeviceIds: string[] = []) {
    const gasIds = [...meters.filter((meter) => meter.type === 'gas').map((meter) => meter.id), ...gasDeviceIds];
    const gasUnits = gasIds.map((id) => getEnergyDisplayUnit(id, states, metadata));
    const gasClass = gasIds.map((id) => metadata[id]?.unit_class ?? getEnergyUnitClass(getEnergyDisplayUnit(id, states, metadata))).find((unitClass) => unitClass === 'energy' || unitClass === 'volume');
    const electricIds = new Set([...meters.filter((meter) => meter.type !== 'gas' && meter.type !== 'water').map((meter) => meter.id), ...electricDeviceIds]);
    const sameUnit = (units: string[], allowed: string[]) => units.length && allowed.includes(units[0]) && units.every((unit) => unit === units[0]) ? units[0] : undefined;
    const gasUnit = gasClass === 'energy'
        ? (!gasIds.some((id) => electricIds.has(id)) && sameUnit(gasUnits, ENERGY_UNITS)) || 'kWh'
        : sameUnit(gasUnits, VOLUME_UNITS) || (metric ? 'm³' : 'ft³');
    const waterUnits = meters.filter((meter) => meter.type === 'water').map((meter) => getEnergyDisplayUnit(meter.id, states, metadata));
    return { gasUnit, waterUnit: sameUnit(waterUnits, VOLUME_UNITS) || (metric ? 'L' : 'gal') };
}

export function getEnergyGasPrecision(meters: EnergyMeter[], states: States, entities: readonly IHassEntityRegistryDisplayEntry[], gasUnit: string): number | undefined {
    const ids = new Set(meters.filter((meter) => meter.type === 'gas' && states.get(meter.id)?.attributes?.unit_of_measurement === gasUnit).map((meter) => meter.id));
    const precisions = entities.flatMap((entity) => {
        const precision = entity.display_precision ?? entity.dp;
        return ids.has(entity.entity_id ?? entity.ei ?? '') && typeof precision === 'number' && Number.isInteger(precision) && precision >= 0 && precision <= 20 ? [precision] : [];
    });
    return precisions.length ? Math.max(...precisions) : undefined;
}

export function findCarbonStatistic(entities: readonly { entity_id: string; platform?: string }[], states: States): string | undefined {
    return entities.find((entity) => entity.platform === 'co2signal' && states.get(entity.entity_id)?.attributes?.unit_of_measurement === '%')?.entity_id;
}

function numericState(state: IHassStateEntry | undefined): number | undefined {
    if (!state?.state.trim()) return undefined;
    const value = Number(state.state);
    return Number.isFinite(value) ? value : undefined;
}

function batteryCapacity(source: EnergySource, states: States): number | undefined {
    let value = typeof source.capacity === 'number' ? source.capacity : undefined;
    if (typeof source.entity_capacity === 'string' && source.entity_capacity) {
        const state = states.get(source.entity_capacity);
        const factor = ({ Wh: 0.001, kWh: 1, MWh: 1000 } as Record<string, number>)[String(state?.attributes?.unit_of_measurement)];
        const amount = numericState(state);
        value = amount !== undefined && factor !== undefined ? amount * factor : undefined;
    }
    return value !== undefined && Number.isFinite(value) && value > 0 ? value : undefined;
}

/** Live SOC is only meaningful for a selected period extending to now. */
export function getDistributionBattery(data: EnergyData, states: States, now = Date.now()): { soc?: number; icon: string } {
    const fallback = { icon: 'mdi:battery-high' };
    if (data.range.end.getTime() < now) return fallback;
    const batteries = data.sources.filter((source) => source.type === 'battery').flatMap((source) => {
        const soc = typeof source.stat_soc === 'string' ? numericState(states.get(source.stat_soc)) : undefined;
        return soc === undefined ? [] : [{ soc, capacity: batteryCapacity(source, states) }];
    });
    if (!batteries.length) return fallback;
    const capacities = batteries.flatMap(({ capacity }) => capacity === undefined ? [] : [capacity]);
    const fallbackCapacity = capacities.length ? capacities.reduce((sum, value) => sum + value, 0) / capacities.length : 1;
    const weight = batteries.reduce((sum, battery) => sum + (battery.capacity ?? fallbackCapacity), 0);
    const soc = batteries.reduce((sum, battery) => sum + battery.soc * (battery.capacity ?? fallbackCapacity), 0) / weight;
    const level = Math.min(100, Math.round(soc / 10) * 10);
    return { soc, icon: soc <= 5 ? 'mdi:battery-alert-variant-outline' : level >= 100 ? 'mdi:battery' : `mdi:battery-${level}` };
}

export function getDistributionCarbon(data: EnergyData, gridIn: number, usedGrid: number): { lowCarbon: number; usedLowCarbon: number } | undefined {
    if (!data.co2SignalEntity || !data.fossilEnergyConsumption) return undefined;
    const fossil = Object.values(data.fossilEnergyConsumption).reduce((sum, value) => sum + (Number.isFinite(value) ? value : 0), 0);
    const usedFossil = gridIn > 0 ? fossil * usedGrid / gridIn : 0;
    return { lowCarbon: gridIn - fossil, usedLowCarbon: usedGrid - Math.min(usedGrid, Math.max(0, usedFossil)) };
}
