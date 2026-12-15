import { cloneDeep } from 'lodash-es';
import type { IHassScreenConfigCard } from '@/types/screenConfig';
import type { TEntityPickerMode } from '@/hooks/useScreenConfiguration';
import { normalizeStatisticsDraft, validateStatisticsDraft } from './statisticsEditorModel';
import { normalizeEnergyDraft, validateEnergyDraft } from './energyEditorModel';
import { initializeTileDraft, validateTileDraft, type EditorRegistry } from './tileEditorModel';

const states = (registry: EditorRegistry) => registry.statesById ?? new Map(registry.states.map((state) => [state.entity_id, state]));

export function normalizeCardEditorDraft(card: IHassScreenConfigCard, mode: TEntityPickerMode, registry: EditorRegistry): IHassScreenConfigCard {
    const data = mode === 'badge' || card.type === 'tile' ? initializeTileDraft(card.data, mode, registry)
        : card.type === 'statistics-graph' ? normalizeStatisticsDraft(card.data, states(registry))
        : card.type.startsWith('energy-') ? normalizeEnergyDraft(card.type, card.data) : card.data;
    return { ...card, data };
}

export function createCardEditorDraft(card: IHassScreenConfigCard, mode: TEntityPickerMode, registry: EditorRegistry) {
    const draft = cloneDeep(card);
    if (draft.type === 'statistics-graph') {
        for (const key of ['min_y_axis', 'max_y_axis'] as const) if (!Number.isFinite(draft.data[key])) draft.data[key] = undefined;
    }
    return normalizeCardEditorDraft(draft, mode, registry);
}

export function validateCardEditorDraft(card: IHassScreenConfigCard, mode: TEntityPickerMode, registry: EditorRegistry) {
    if (mode === 'badge' || card.type === 'tile') return validateTileDraft(card.data, mode, registry);
    if (card.type === 'statistics-graph') return validateStatisticsDraft(card.data);
    return card.type.startsWith('energy-') && validateEnergyDraft(card.data);
}

const CARD_EDITOR_TITLE_KEYS: Readonly<Record<string, string>> = {
    tile: 'page.screen.tileCardConfiguration',
    'statistics-graph': 'page.screen.statisticsGraphConfiguration',
    'energy-date-selection': 'page.screen.energyDatePickerConfiguration',
    'energy-distribution': 'page.screen.energyDistributionConfiguration',
    'energy-usage-graph': 'page.screen.energyUsageGraphConfiguration',
    'energy-sources-table': 'page.screen.energySourcesTableConfiguration',
};

export const getCardEditorTitleKey = (type: string, mode: TEntityPickerMode) => mode === 'badge'
    ? 'page.screen.badgeConfiguration'
    : CARD_EDITOR_TITLE_KEYS[type] ?? (type.startsWith('energy-') ? 'page.screen.energyCardConfiguration' : 'page.screen.tileCardConfiguration');
