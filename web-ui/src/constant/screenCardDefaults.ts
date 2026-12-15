import type { IHassScreenConfigCard, TStatisticEntityConfig } from '@/types/screenConfig';
import type { THassStatisticsType } from '@/types/statistics';
import { ENERGY_COLLECTION_KEY_PREFIX } from '@/utils/energyCollectionKey';

export const DEFAULT_ENERGY_SOURCE_TYPES = ['grid', 'solar', 'battery', 'home'] as const;

export function createStatisticsCardDefaults() {
    return {
        full_width: true, title: '', entities: [] as TStatisticEntityConfig[], chart_type: 'line' as const,
        period: 'hour' as const, time_range: '1d', days_to_show: 1, stat_types: [] as THassStatisticsType[],
    };
}

export function createEnergyCardDefaults(type: string): IHassScreenConfigCard['data'] {
    return {
        full_width: true, collection_key: ENERGY_COLLECTION_KEY_PREFIX, ...(type === 'energy-date-selection' ? {} : { title: '' }),
        ...(type === 'energy-sources-table' ? { types: [...DEFAULT_ENERGY_SOURCE_TYPES], show_only_totals: false } : {}),
    };
}

export function createScreenCardDefaults(type: string, tileFullWidth = true, tileEntityId = ''): IHassScreenConfigCard {
    const data = type === 'tile' ? { entity: tileEntityId, full_width: tileFullWidth, actionConfig: {} }
        : type === 'statistics-graph' ? createStatisticsCardDefaults() : createEnergyCardDefaults(type);
    return { type, data };
}
