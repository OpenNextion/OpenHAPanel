import type { IHassScreenConfigCard } from '@/types/screenConfig';
import { isEnergyCollectionKeyValid } from '@/utils/energyCollectionKey';
import { createEnergyCardDefaults } from '@/constant/screenCardDefaults';

export const ENERGY_SOURCE_TYPES = ['grid', 'solar', 'battery', 'home', 'gas', 'water'];
export const getEnergyEditorFields = (type: string) => ({ title: type !== 'energy-date-selection', sources: type === 'energy-sources-table' });

export function normalizeEnergyDraft(type: string, data: IHassScreenConfigCard['data']): IHassScreenConfigCard['data'] {
    const fields = getEnergyEditorFields(type);
    const defaults = createEnergyCardDefaults(type);
    return {
        // Existing cards with an omitted key still use the default collection.
        ...defaults, ...data, full_width: true, collection_key: String(data.collection_key ?? ''),
        ...(fields.title ? { title: String(data.title ?? '') } : {}),
        ...(fields.sources ? { types: data.types ?? defaults.types, show_only_totals: Boolean(data.show_only_totals) } : {}),
    };
}

export const validateEnergyDraft = (data: IHassScreenConfigCard['data']) => isEnergyCollectionKeyValid(data.collection_key ?? '');
