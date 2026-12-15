import type { IHassStateEntry } from '@/types/haRegistry';
import type { IHassScreenConfigCard, TStatisticEntityConfig } from '@/types/screenConfig';
import type { IHassStatisticMetadata, THassStatisticsPeriod, THassStatisticsType } from '@/types/statistics';
import { createStatisticsCardDefaults } from '@/constant/screenCardDefaults';
import { STATISTICS_TIME_RANGES, getDefaultStatisticsTimeRange, resolveStatisticsTimeRange, statisticsRangeToDays } from '@/utils/statisticsTimeRange';
import { getSupportedStatisticTypes, STATISTIC_TYPES } from '@/utils/statisticsCapabilities';
export { statisticsRangeToDays };
export { STATISTIC_TYPES };

type CardData = IHassScreenConfigCard['data'];
type States = ReadonlyMap<string, IHassStateEntry>;
export type StatisticsMetadata = ReadonlyMap<string, IHassStatisticMetadata>;
export const EMPTY_STATISTICS_METADATA: StatisticsMetadata = new Map();
export const MAX_STATISTIC_ENTITIES = 5;
export const STATISTIC_PERIODS = [['5minute', '5 minutes'], ['hour', 'Hour'], ['day', 'Day'], ['week', 'Week'], ['month', 'Month']] as const;
export const statisticEntityId = (entry: TStatisticEntityConfig) => typeof entry === 'string' ? entry : entry.entity;
export const getStatisticsEntityIds = (data: CardData) => (data.entities ?? []).map(statisticEntityId);
export const getStatisticsRanges = (period: THassStatisticsPeriod = 'hour'): string[] => STATISTICS_TIME_RANGES[period] ?? STATISTICS_TIME_RANGES.hour;
export function changeStatisticsPeriod(data: CardData, period: THassStatisticsPeriod): CardData {
    const timeRange = getDefaultStatisticsTimeRange(period);
    return { ...data, period, time_range: timeRange, days_to_show: statisticsRangeToDays(timeRange) };
}
export const hasExternalStatistic = (data: CardData) => getStatisticsEntityIds(data).some((id) => id.includes(':'));

function getDisplayUnit(id: string, states: States, metadata: StatisticsMetadata) {
    const unit = states.get(id)?.attributes?.unit_of_measurement;
    return unit === undefined ? metadata.get(id)?.statistics_unit_of_measurement : unit;
}

export const getStatisticsUnits = (data: CardData, states: States, metadata: StatisticsMetadata = EMPTY_STATISTICS_METADATA) =>
    [...new Set(getStatisticsEntityIds(data).map((id) => getDisplayUnit(id, states, metadata)).filter((unit): unit is string => typeof unit === 'string' && Boolean(unit)))];

function metadataSupportsType(meta: IHassStatisticMetadata | undefined, type: THassStatisticsType) {
    return getSupportedStatisticTypes(meta).includes(type);
}

export function isStatisticTypeEnabled(type: THassStatisticsType, data: CardData, metadata: StatisticsMetadata) {
    return getStatisticsEntityIds(data).some((id) => metadataSupportsType(metadata.get(id), type));
}

export function getAvailableStatisticTypes(data: CardData, metadata: StatisticsMetadata, states?: States): THassStatisticsType[] {
    const supported = new Set(getStatisticsEntityIds(data).flatMap((id) => getSupportedStatisticTypes(metadata.get(id), states?.get(id))));
    return STATISTIC_TYPES.filter((type) => supported.has(type));
}

function hasSameStatisticTypes(previous: readonly THassStatisticsType[] | undefined, next: readonly THassStatisticsType[]) {
    return previous !== undefined && previous.length === next.length && next.every((type) => previous.includes(type));
}

export function canSelectStatisticEntity(id: string, data: CardData, metadata: StatisticsMetadata, replacing?: string) {
    const ids = getStatisticsEntityIds(data);
    if (id !== replacing && ids.includes(id)) return false;
    const candidate = metadata.get(id);
    if (!candidate) return false;
    // HA allows changing the only selected statistic to another unit class.
    if (replacing && ids.length <= 1) return true;
    const first = ids.map((selected) => metadata.get(selected)).find((meta) => meta !== undefined);
    if (first?.unit_class) return candidate.unit_class === first.unit_class;
    if (first?.statistics_unit_of_measurement) return candidate.statistics_unit_of_measurement === first.statistics_unit_of_measurement;
    return true;
}

export function normalizeStatisticsDraft(data: CardData, states: States): CardData {
    const defaults = createStatisticsCardDefaults();
    const units = getStatisticsUnits(data, states);
    const period = data.period ?? defaults.period;
    const timeRange = resolveStatisticsTimeRange(data) ?? getDefaultStatisticsTimeRange(period);
    return {
        ...defaults, ...data, full_width: true, title: String(data.title ?? ''), entities: data.entities ?? [],
        chart_type: data.chart_type === 'bar' ? 'bar' : 'line', period, time_range: timeRange,
        days_to_show: statisticsRangeToDays(timeRange), stat_types: data.stat_types ?? ['mean'],
        // Compatibility is reconciled only after HA metadata has loaded.
        unit: typeof data.unit === 'string' ? data.unit : units[0] ?? '', unit_class: undefined,
    };
}

export function reconcileStatisticsDraft(data: CardData, states: States, metadata: StatisticsMetadata): CardData {
    // Keep the user's selection while the empty editor disables all checkboxes.
    // The editor session remembers which capability group this selection belongs to.
    if (!data.entities?.length) return normalizeStatisticsDraft({ ...data, unit: '' }, states);
    // Recorder may not know a newly added statistic yet. Keep the user's draft
    // until every selected statistic has authoritative capability metadata.
    if (getStatisticsEntityIds(data).some((id) => !metadata.has(id))) return normalizeStatisticsDraft(data, states);
    const units = getStatisticsUnits(data, states, metadata);
    const availableTypes = getAvailableStatisticTypes(data, metadata);
    const selectedTypes = data.stat_types ?? availableTypes;
    const supportedTypes = selectedTypes.filter((type) => availableTypes.includes(type));
    const resetPeriod = data.period === '5minute' && hasExternalStatistic(data);
    const hourlyRange = getStatisticsRanges('hour').find((range) => statisticsRangeToDays(range) === statisticsRangeToDays(data.time_range ?? '1d')) ?? getDefaultStatisticsTimeRange('hour');
    return normalizeStatisticsDraft({
        ...data,
        // An explicit empty selection stays empty. If all selected types became
        // unsupported, HA falls back to the new statistics' available types.
        stat_types: selectedTypes.length && !supportedTypes.length ? availableTypes : supportedTypes,
        unit: units.includes(data.unit ?? '') ? data.unit : units[0] ?? '',
        ...(resetPeriod ? { period: 'hour', time_range: hourlyRange } : {}),
    }, states);
}

export function validateStatisticsDraft(data: CardData) {
    const min = data.min_y_axis, max = data.max_y_axis;
    return Boolean(data.entities?.length) && (min === undefined || Number.isFinite(min)) && (max === undefined || Number.isFinite(max))
        && (min === undefined || max === undefined || max > min);
}

export function addStatisticEntity(data: CardData, id: string, states: States, metadata: StatisticsMetadata, previousTypes?: readonly THassStatisticsType[]): CardData {
    if ((data.entities?.length ?? 0) >= MAX_STATISTIC_ENTITIES || !canSelectStatisticEntity(id, data, metadata)) return data;
    const empty = !data.entities?.length;
    const availableTypes = getSupportedStatisticTypes(metadata.get(id));
    return reconcileStatisticsDraft({
        ...data, entities: [...data.entities ?? [], id],
        ...(empty ? { unit: '', stat_types: hasSameStatisticTypes(previousTypes, availableTypes) ? data.stat_types : availableTypes } : {}),
    }, states, metadata);
}

export function removeStatisticEntity(data: CardData, id: string, states: States, metadata: StatisticsMetadata | null): CardData {
    const entities = (data.entities ?? []).filter((entry) => statisticEntityId(entry) !== id);
    const next = { ...data, entities, ...(!entities.length ? { unit: '' } : {}) };
    return metadata ? reconcileStatisticsDraft(next, states, metadata) : normalizeStatisticsDraft(next, states);
}

export function replaceStatisticEntity(data: CardData, previous: string, next: string, states: States, metadata: StatisticsMetadata): CardData {
    if (!canSelectStatisticEntity(next, data, metadata, previous)) return data;
    const availableTypes = getSupportedStatisticTypes(metadata.get(next));
    const resetTypes = data.entities?.length === 1 && !hasSameStatisticTypes(getAvailableStatisticTypes(data, metadata), availableTypes);
    return reconcileStatisticsDraft({ ...data,
        entities: (data.entities ?? []).map((entry) => statisticEntityId(entry) === previous ? typeof entry === 'string' ? next : { ...entry, entity: next } : entry),
        ...(resetTypes ? { stat_types: availableTypes } : {}),
    }, states, metadata);
}

export function updateStatisticDetails(data: CardData, id: string, details: { name?: string; color?: string }): CardData {
    return { ...data, entities: (data.entities ?? []).map((entry) => {
        if (statisticEntityId(entry) !== id) return entry;
        const next = { ...(typeof entry === 'string' ? { entity: entry } : entry), ...details };
        return next.name || next.color ? next : id;
    }) };
}
