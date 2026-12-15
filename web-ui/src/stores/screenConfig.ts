import { cloneDeep } from 'lodash-es';
import { writable } from 'svelte/store';
import { shouldShowHassEntityIconBackground } from '@/constant';
import { normalizeTileFeaturePosition, type TTileFeaturePosition } from '@/constant/tileFeaturePosition';
import type { IHassScreenActionConfig, IHassScreenConfigBadge, IHassScreenConfigCard, IHassScreenConfigFeature, IHassScreenConfigItem, THassScreenConfigProtocolItem } from '@/types/screenConfig';
import { getStatisticsDaysToShow, resolveStatisticsTimeRange } from '@/utils/statisticsTimeRange';

interface IScreenConfigStore {
    screens: IHassScreenConfigItem[];
}

const INIT_VALUE: IScreenConfigStore = {
    screens: [],
};

export const MAX_SCREEN_BADGE_COUNT = 4;

export function shouldShowScreenEntityIconBackground(entityId: string, actionConfig?: IHassScreenActionConfig) {
    return shouldShowHassEntityIconBackground(entityId, actionConfig?.icon_tap_action?.action);
}

export const screenConfigStore = writable<IScreenConfigStore>(cloneDeep(INIT_VALUE));

function normalizeScreens(screens: IHassScreenConfigItem[]) {
    return screens.map((screen) => ({
        ...screen,
        columns: Number.isInteger(screen.columns) && screen.columns > 0 ? screen.columns : 1,
        cards: screen.cards?.map((card) => ({
            ...card,
            id: card.id ?? createScreenCardId(),
            data: card.type === 'tile'
                ? normalizeTileFeaturePosition({ ...card.data, full_width: card.data.full_width ?? true })
                : card.type === 'statistics-graph'
                    ? { ...card.data, time_range: resolveStatisticsTimeRange(card.data), days_to_show: getStatisticsDaysToShow(card.data) }
                    : { ...card.data },
        })),
    }));
}

export function setScreenConfigs(screens: THassScreenConfigProtocolItem[]) {
    const webScreens = screens.map((screen) => ({
        ...screen,
        cards: screen.cards?.map((card) => ({ ...card, id: createScreenCardId() })),
    }));
    screenConfigStore.set({ screens: cloneDeep(normalizeScreens(webScreens)) });
}

export function updateScreenConfigs(screens: IHassScreenConfigItem[]) {
    screenConfigStore.update((store) => ({ ...store, screens: cloneDeep(normalizeScreens(screens)) }));
}

export function updateScreenColumns(index: number, columns: number) {
    screenConfigStore.update((store) => ({
        ...store,
        screens: store.screens.map((screen) => (screen.index === index ? { ...screen, columns } : screen)),
    }));
}

export function updateScreenTitle(index: number, title: string) {
    screenConfigStore.update((store) => ({
        ...store,
        screens: store.screens.map((screen) => (screen.index === index ? { ...screen, title } : screen)),
    }));
}

export function removeScreenConfig(index: number) {
    screenConfigStore.update((store) => ({
        ...store,
        screens: store.screens.filter((screen) => screen.index !== index).map((screen, nextIndex) => ({ ...screen, index: nextIndex })),
    }));
}

export function reorderScreenConfigs(sourceIndex: number, targetIndex: number) {
    if (sourceIndex === targetIndex) return;
    screenConfigStore.update((store) => {
        const screens = cloneDeep(store.screens);
        const sourcePosition = screens.findIndex((screen) => screen.index === sourceIndex);
        const targetPosition = screens.findIndex((screen) => screen.index === targetIndex);
        if (sourcePosition < 0 || targetPosition < 0) return store;

        const [movedScreen] = screens.splice(sourcePosition, 1);
        screens.splice(targetPosition, 0, movedScreen);
        return {
            ...store,
            screens: screens.map((screen, index) => ({ ...screen, index })),
        };
    });
}

export function reorderScreenCards(index: number, sourceEntityId: string, targetEntityId: string) {
    if (sourceEntityId === targetEntityId) return;
    screenConfigStore.update((store) => ({
        ...store,
        screens: store.screens.map((screen) => {
            if (screen.index !== index) return screen;
            const cards = cloneDeep(screen.cards ?? []);
            const sourcePosition = cards.findIndex((card) => (card.id ?? card.data.entity) === sourceEntityId);
            const targetPosition = cards.findIndex((card) => (card.id ?? card.data.entity) === targetEntityId);
            if (sourcePosition < 0 || targetPosition < 0) return screen;

            const [movedCard] = cards.splice(sourcePosition, 1);
            cards.splice(targetPosition, 0, movedCard);
            return { ...screen, cards };
        }),
    }));
}

export function addScreenCard(index: number, card: IHassScreenConfigCard) {
    screenConfigStore.update((store) => ({
        ...store,
        screens: store.screens.map((screen) => {
            if (screen.index !== index) return screen;
            const cards = screen.cards ?? [];
            if (card.type === 'tile' && cards.some((item) => item.type === 'tile' && item.data.entity === card.data.entity)) return screen;
            return { ...screen, cards: [cloneDeep({ ...card, id: card.id ?? createScreenCardId() }), ...cards] };
        }),
    }));
}

export function addScreenBadge(index: number, badge: IHassScreenConfigBadge) {
    screenConfigStore.update((store) => ({
        ...store,
        screens: store.screens.map((screen) => {
            if (screen.index !== index) return screen;
            const badges = screen.badges ?? [];
            if (badges.length >= MAX_SCREEN_BADGE_COUNT || badges.some((item) => item.data.entity === badge.data.entity)) return screen;
            return { ...screen, badges: [cloneDeep(badge), ...badges] };
        }),
    }));
}

export function removeScreenCard(index: number, entityId: string) {
    screenConfigStore.update((store) => ({
        ...store,
        screens: store.screens.map((screen) =>
            screen.index === index ? { ...screen, cards: (screen.cards ?? []).filter((card) => card.id !== entityId && !(card.type === 'tile' && card.data.entity === entityId)) } : screen,
        ),
    }));
}

function createScreenCardId() {
    return globalThis.crypto?.randomUUID?.() ?? `card-${Date.now()}-${Math.random().toString(36).slice(2, 9)}`;
}

export function updateScreenCardById(index: number, cardId: string, updates: Partial<IHassScreenConfigCard>) {
    screenConfigStore.update((store) => ({
        ...store,
        screens: store.screens.map((screen) => screen.index !== index ? screen : {
            ...screen,
            cards: (screen.cards ?? []).map((card) => card.id === cardId
                ? { ...card, ...cloneDeep(updates), id: card.id, data: { ...card.data, ...(updates.data ?? {}) } }
                : card),
        }),
    }));
}

export function removeScreenCardById(index: number, cardId: string) {
    screenConfigStore.update((store) => ({
        ...store,
        screens: store.screens.map((screen) => screen.index === index
            ? { ...screen, cards: (screen.cards ?? []).filter((card) => card.id !== cardId) }
            : screen),
    }));
}

export function removeScreenBadge(index: number, entityId: string) {
    screenConfigStore.update((store) => ({
        ...store,
        screens: store.screens.map((screen) =>
            screen.index === index ? { ...screen, badges: (screen.badges ?? []).filter((badge) => badge.data.entity !== entityId) } : screen,
        ),
    }));
}

export function updateScreenCardActionConfig(index: number, entityId: string, actionConfig: IHassScreenActionConfig) {
    screenConfigStore.update((store) => ({
        ...store,
        screens: store.screens.map((screen) =>
            screen.index === index
                ? {
                      ...screen,
                      cards: (screen.cards ?? []).map((card) =>
                          card.data.entity === entityId ? { ...card, data: { ...card.data, actionConfig: cloneDeep(actionConfig) } } : card,
                      ),
                  }
                : screen,
        ),
    }));
}

export function updateScreenCard(index: number, currentEntityId: string, entityId: string, actionConfig: IHassScreenActionConfig, fullWidth?: boolean, features?: IHassScreenConfigFeature[], featuresPosition?: TTileFeaturePosition) {
    screenConfigStore.update((store) => ({
        ...store,
        screens: store.screens.map((screen) =>
            screen.index === index
                ? {
                      ...screen,
                      cards: (screen.cards ?? []).map((card) =>
                          card.data.entity === currentEntityId
                              ? {
                                    ...card,
                                    data: {
                                        ...card.data,
                                        entity: entityId,
                                        actionConfig: cloneDeep(actionConfig),
                                        ...(fullWidth === undefined ? {} : { full_width: fullWidth }),
                                        ...(features === undefined ? {} : { features: cloneDeep(features) }),
                                        ...(featuresPosition === undefined ? {} : { features_position: featuresPosition === 'inline' ? 'inline' as const : undefined }),
                                    },
                                }
                              : card,
                      ),
                  }
                : screen,
        ),
    }));
}

export function updateScreenBadge(index: number, currentEntityId: string, entityId: string, name: string, actionConfig: IHassScreenActionConfig) {
    screenConfigStore.update((store) => ({
        ...store,
        screens: store.screens.map((screen) =>
            screen.index === index
                ? {
                      ...screen,
                      badges: (screen.badges ?? []).map((badge) =>
                          badge.data.entity === currentEntityId
                              ? { ...badge, data: { ...badge.data, entity: entityId, name, actionConfig: cloneDeep(actionConfig) } }
                              : badge,
                      ),
                  }
                : screen,
        ),
    }));
}
