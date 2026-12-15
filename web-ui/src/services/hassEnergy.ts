import { get } from 'svelte/store';
import { t } from 'svelte-i18n';
import { homeAssistantWebSocket } from '@/wsForHA';
import { homeAssistantStore } from '@/stores/homeassistant';
import { haRegistryStore } from '@/stores/haRegistry';
import type { EnergyData, EnergyRange, EnergySource } from '@/types/energy';
import type { IHassStatisticMetadata, IHassStatisticPoint } from '@/types/statistics';
import { extractEnergyMeters } from './energyModel';
import { findCarbonStatistic, getEnergyDisplayUnit, getEnergyGasPrecision, getEnergyUnitClass, getEnergyUtilityUnits } from './energyDisplay';
import { getEnergyUsageTimePolicy } from './energyUsageTimeRange';
import { energyCostStatisticIds } from './energyCosts';

interface HAConfig { time_zone: string; location_name: string; currency?: string; unit_system?: Record<string, string> }
interface Preferences { energy_sources: EnergySource[]; device_consumption?: { stat_consumption: string }[]; device_consumption_gas?: { stat_consumption: string }[] }
let configuration: { connection: string; loaded: number; promise: Promise<{ config: HAConfig; prefs: Preferences }> } | undefined;
let carbonRegistry: { connection: string; loaded: number; promise: Promise<{ entity_id: string; platform?: string }[]> } | undefined;
let energyInfo: { connection: string; loaded: number; promise: Promise<{ cost_sensors: Record<string, string> }> } | undefined;

export function energyConnectionKey() {
    const info = get(homeAssistantStore).connectionInfo;
    return JSON.stringify([info?.hassUrl, info?.tokenGeneratedAt, info?.longLivedToken, info?.enabled]);
}

async function command<T>(message: { type: string; [key: string]: unknown }, noPreferences = false): Promise<T> {
    const reply = await homeAssistantWebSocket.sendForReply<T>(message);
    const error = reply.error as { code?: string; message?: string } | undefined;
    if (noPreferences && reply.success === false && error?.code === 'not_found') return { energy_sources: [] } as T;
    if (reply.success === false || reply.result === undefined) throw new Error(error?.message ?? `Failed to load ${message.type}`);
    return reply.result;
}

export async function getEnergyConfiguration() {
    const connection = energyConnectionKey();
    if (!configuration || configuration.connection !== connection || Date.now() - configuration.loaded > 60_000) {
        const promise = Promise.all([command<HAConfig>({ type: 'get_config' }), command<Preferences>({ type: 'energy/get_prefs' }, true)]).then(([config, prefs]) => ({ config, prefs }));
        const entry = { connection, loaded: Date.now(), promise };
        configuration = entry;
        void promise.catch(() => { if (configuration === entry) configuration = undefined; });
    }
    return configuration.promise;
}

async function loadEnergyCostSensors(): Promise<Record<string, string>> {
    const connection = energyConnectionKey();
    if (!energyInfo || energyInfo.connection !== connection || Date.now() - energyInfo.loaded > 60_000) {
        const entry = { connection, loaded: Date.now(), promise: command<{ cost_sensors: Record<string, string> }>({ type: 'energy/info' }) };
        energyInfo = entry;
        void entry.promise.catch(() => { if (energyInfo === entry) energyInfo = undefined; });
    }
    try {
        return (await energyInfo.promise).cost_sensors ?? {};
    } catch (error) {
        // Explicit cost statistics still work if generated-cost discovery is unavailable.
        console.warn('Failed to load energy cost sensors', error);
        return {};
    }
}

async function loadCarbonData(range: EnergyRange, period: EnergyData['period'], gridIds: string[]): Promise<Pick<EnergyData, 'co2SignalEntity' | 'fossilEnergyConsumption'>> {
    if (!gridIds.length) return {};
    try {
        const connection = energyConnectionKey();
        // The display registry omits platform; use the full registry for exact HA discovery.
        if (!carbonRegistry || carbonRegistry.connection !== connection || Date.now() - carbonRegistry.loaded > 60_000) {
            const entry = { connection, loaded: Date.now(), promise: command<{ entity_id: string; platform?: string }[]>({ type: 'config/entity_registry/list' }) };
            carbonRegistry = entry;
            void entry.promise.catch(() => { if (carbonRegistry === entry) carbonRegistry = undefined; });
        }
        const entities = await carbonRegistry.promise;
        const co2SignalEntity = findCarbonStatistic(entities, get(haRegistryStore).statesById);
        if (!co2SignalEntity) return {};
        const fossilEnergyConsumption = await command<Record<string, number>>({
            type: 'energy/fossil_energy_consumption',
            start_time: range.start.toISOString(), end_time: range.end.toISOString(),
            energy_statistic_ids: gridIds, co2_statistic_id: co2SignalEntity, period,
        });
        return { co2SignalEntity, fossilEnergyConsumption };
    } catch (error) {
        // Optional carbon data must not prevent the existing energy cards from rendering.
        console.warn('Failed to load energy carbon data', error);
        return {};
    }
}

function dateParts(date: Date, zone: string) {
    return Object.fromEntries(new Intl.DateTimeFormat('en-GB', { timeZone: zone, year: 'numeric', month: '2-digit', day: '2-digit', hour: '2-digit', minute: '2-digit', second: '2-digit', hourCycle: 'h23' }).formatToParts(date).filter((p) => p.type !== 'literal').map((p) => [p.type, Number(p.value)]));
}
function midnight(year: number, month: number, day: number, zone: string) {
    const wall = Date.UTC(year, month - 1, day);
    let value = wall;
    for (let iteration = 0; iteration < 4; iteration++) {
        const p = dateParts(new Date(value), zone);
        const offset = Date.UTC(p.year, p.month - 1, p.day, p.hour, p.minute, p.second) - value;
        const next = wall - offset;
        if (next === value) break;
        value = next;
    }
    return new Date(value);
}
export function energyToday(zone: string, now = new Date()): EnergyRange {
    const p = dateParts(now, zone);
    return { start: midnight(p.year, p.month, p.day, zone), end: midnight(p.year, p.month, p.day + 1, zone) };
}

export async function loadEnergyDateData(selectedRange?: EnergyRange): Promise<EnergyData> {
    const { config, prefs } = await getEnergyConfiguration();
    const range = selectedRange ?? energyToday(config.time_zone);
    const days = (range.end.getTime() - range.start.getTime()) / 86_400_000;
    const start = dateParts(range.start, config.time_zone), end = dateParts(range.end, config.time_zone);
    const wholeMonths = start.day === 1 && end.day === 1 && start.hour === 0 && end.hour === 0;
    const period = days > 35 && wholeMonths ? 'month' : days > 2 ? 'day' : 'hour';
    return { configured: Boolean(prefs.energy_sources?.length), homeName: prefs.energy_sources?.find((source) => source.type === 'home')?.name || config.location_name, timeZone: config.time_zone, range, period, meters: [], statistics: {}, metadata: {}, sources: prefs.energy_sources ?? [] };
}

export async function loadEnergyData(selectedRange?: EnergyRange): Promise<EnergyData> {
    return loadEnergyStatistics(selectedRange, false);
}

/** Usage reads its grid costs for the shared energy-card summary; other energy statistics stay independent. */
export async function loadEnergyUsageData(selectedRange?: EnergyRange): Promise<EnergyData> {
    return loadEnergyStatistics(selectedRange, true);
}

async function loadEnergyStatistics(selectedRange: EnergyRange | undefined, usage: boolean): Promise<EnergyData> {
    const base = await loadEnergyDateData(selectedRange);
    if (usage) base.period = getEnergyUsageTimePolicy(base.range, base.timeZone).sourcePeriod;
    const { config, prefs } = await getEnergyConfiguration();
    const { range, period, sources } = base;
    const meters = extractEnergyMeters(sources);
    const gasDeviceIds = (prefs.device_consumption_gas ?? []).map((device) => device.stat_consumption);
    const electricDeviceIds = (prefs.device_consumption ?? []).map((device) => device.stat_consumption);
    const costSources = usage ? sources.filter((source) => source.type === 'grid') : sources;
    const costSensors = costSources.some((source) => ['grid', 'gas', 'water'].includes(source.type)) ? await loadEnergyCostSensors() : {};
    const costIds = energyCostStatisticIds(costSources, costSensors);
    const ids = [...new Set([...meters.map((meter) => meter.id), ...gasDeviceIds, ...costIds])];
    const metadataList = ids.length ? await command<IHassStatisticMetadata[]>({ type: 'recorder/get_statistics_metadata', statistic_ids: ids }) : [];
    const metadata = Object.fromEntries(metadataList.map((item) => [item.statistic_id, item]));
    const { statesById: states, entities } = get(haRegistryStore);
    const { gasUnit, waterUnit } = getEnergyUtilityUnits(meters, states, metadata, config.unit_system?.length === 'km', gasDeviceIds, electricDeviceIds);
    const gasDisplayPrecision = getEnergyGasPrecision(meters, states, entities, gasUnit);
    const groups = new Map<string, { ids: string[]; units?: Record<string, string> }>();
    for (const meter of meters) {
        const meta = metadata[meter.id];
        const rawUnit = getEnergyDisplayUnit(meter.id, states, metadata);
        const unitClass = meta?.unit_class ?? getEnergyUnitClass(rawUnit);
        meter.unit = meter.type === 'gas' ? gasUnit : meter.type === 'water' ? waterUnit : unitClass === 'energy' ? 'kWh' : rawUnit;
        const units = unitClass && meter.unit ? { [unitClass]: meter.unit } : undefined;
        const key = JSON.stringify(units ?? {});
        const group = groups.get(key) ?? { ids: [], units };
        if (!group.ids.includes(meter.id)) group.ids.push(meter.id);
        groups.set(key, group);
    }
    if (costIds.length) {
        // Monetary statistics use HA's currency, never energy/volume unit conversion.
        const group = groups.get('{}') ?? { ids: [] };
        for (const id of costIds) if (!group.ids.includes(id)) group.ids.push(id);
        groups.set('{}', group);
    }
    const [results, carbon] = await Promise.all([
        Promise.all([...groups.values()].map((group) => command<Record<string, IHassStatisticPoint[]>>({ type: 'recorder/statistics_during_period', start_time: range.start.toISOString(), end_time: range.end.toISOString(), statistic_ids: group.ids, period, types: ['change'], ...(group.units ? { units: group.units } : {}) }))),
        usage ? Promise.resolve({}) : loadCarbonData(range, period, [...new Set(meters.filter((meter) => meter.role === 'gridIn').map((meter) => meter.id))]),
    ]);
    const statistics = Object.assign({}, ...results);
    return { ...base, meters, statistics, metadata, gasUnit, waterUnit, gasDisplayPrecision, currency: config.currency, costSensors, ...carbon };
}
