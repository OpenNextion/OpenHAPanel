import type { IHassScreenConfigCard, IHassScreenActionConfig } from '@/types/screenConfig';
import { getTileFeaturePosition } from '@/constant/tileFeaturePosition';
import { getHassEntityPresentation, normalizeHassEntityAction } from '@/hooks/useHassEntity';
import type { TActionSelection, TEntityPickerMode } from '@/hooks/useScreenConfiguration';

type CardData = IHassScreenConfigCard['data'];
export type EditorRegistry = NonNullable<Parameters<typeof getHassEntityPresentation>[1]>;
export const toActionSelection = (action: IHassScreenActionConfig[keyof IHassScreenActionConfig]) => action?.action ?? 'default';

export function normalizeTileDraft(data: CardData, mode: TEntityPickerMode): CardData {
    if (mode === 'badge') return data;
    const position = data.features?.length ? getTileFeaturePosition(data.features_position) : 'bottom';
    return { ...data, features: data.features ?? [], features_position: position, full_width: position === 'inline' ? true : data.full_width ?? true };
}

export function initializeTileDraft(data: CardData, mode: TEntityPickerMode, registry: EditorRegistry): CardData {
    const entityId = String(data.entity ?? '');
    const presentation = getHassEntityPresentation(entityId, registry, { variant: mode });
    const interactions = mode === 'badge' ? presentation.config?.badgeInteractions ?? presentation.interactions : presentation.interactions;
    const action = (selection: TActionSelection) => selection === 'default' ? undefined : { action: selection };
    return normalizeTileDraft({ ...data, entity: entityId, actionConfig: {
        tap_action: action(normalizeHassEntityAction(toActionSelection(data.actionConfig?.tap_action), entityId, registry, 'tap', mode)),
        hold_action: action(interactions.hold.supported ? normalizeHassEntityAction(toActionSelection(data.actionConfig?.hold_action), entityId, registry, 'hold', mode) : 'default'),
        icon_tap_action: action(normalizeHassEntityAction(toActionSelection(data.actionConfig?.icon_tap_action), entityId, registry, 'iconTap')),
    } }, mode);
}

export function changeTileEntity(data: CardData, entityId: string): CardData {
    if (entityId === data.entity) return data;
    return { ...data, entity: entityId, actionConfig: {}, features: [], features_position: 'bottom' };
}

export function updateTileInteraction(config: IHassScreenActionConfig | undefined, key: keyof IHassScreenActionConfig, selection: TActionSelection): IHassScreenActionConfig {
    return { ...config, [key]: selection === 'default' ? undefined : { action: selection } };
}

export const validateTileDraft = (data: CardData, mode: TEntityPickerMode, registry: EditorRegistry) => Boolean(data.entity && getHassEntityPresentation(data.entity, registry, { variant: mode }).supported);
